
#include <stdint.h>
#include <stddef.h>

#include "atl2s/arch.hpp"
#include "atl2s/boot_info.hpp"
#include "../../core/console.hpp"

extern "C" uint64_t ring3_exit_code;

namespace ATL2S::Arch {

static constexpr uint64_t PAGE_SIZE = 4096;
static constexpr uint64_t TWO_MB = 0x200000;
static constexpr uint64_t ONE_GB = 0x40000000;
static constexpr uint64_t FOUR_GB = 0x100000000;

static constexpr uint64_t STACK_SAFETY_MARGIN = 0x40000;

static constexpr uint64_t USER_BASE = 0x40000000;

/*
 * User executable:
 *   8 page tables * 512 pages = 4096 pages = 16 MiB
 *
 * User stack:
 *   64 pages = 256 KiB
 *
 * The executable occupies the first 16 MiB.
 * The stack occupies the following 256 KiB.
 */
static constexpr uint64_t USER_PAGE_TABLE_COUNT = 8;
static constexpr uint64_t USER_PAGE_COUNT =
    USER_PAGE_TABLE_COUNT * 512;
static constexpr uint64_t USER_SIZE =
    USER_PAGE_COUNT * PAGE_SIZE;

static constexpr uint64_t USER_STACK_PAGE_COUNT = 64;
static constexpr uint64_t USER_STACK_SIZE =
    USER_STACK_PAGE_COUNT * PAGE_SIZE;

static constexpr uint64_t USER_STACK_ADDRESS =
    USER_BASE + USER_SIZE;

static constexpr uint64_t USER_STACK_TOP =
    USER_STACK_ADDRESS + USER_STACK_SIZE;

static constexpr uint64_t PAGE_PRESENT = 1ULL;
static constexpr uint64_t PAGE_WRITABLE = 2ULL;
static constexpr uint64_t PAGE_USER = 4ULL;
static constexpr uint64_t PAGE_HUGE = 1ULL << 7;

alignas(4096) static uint64_t pml4[512];
alignas(4096) static uint64_t pdpt[512];
alignas(4096) static uint64_t page_directories[4][512];

alignas(4096) static uint64_t user_page_tables[USER_PAGE_TABLE_COUNT][512];
alignas(4096) static uint64_t user_stack_page_table[512];

alignas(4096) static uint8_t user_memory[USER_SIZE];
alignas(4096) static uint8_t user_stack[USER_STACK_SIZE];

static bool paging_ready = false;

extern "C" {
void x86_64_enter_user(uint64_t entry, uint64_t stack);
}

static uint16_t read16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

static uint32_t read32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static uint64_t read64(const uint8_t* p)
{
    return static_cast<uint64_t>(read32(p)) |
           (static_cast<uint64_t>(read32(p + 4)) << 32);
}

static bool below_four_gb(uint64_t address, uint64_t length)
{
    if (address >= FOUR_GB)
        return false;

    if (length > FOUR_GB - address)
        return false;

    return true;
}

static uint64_t read_current_stack()
{
    uint64_t rsp;

    __asm__ __volatile__(
        "mov %%rsp, %0"
        : "=r"(rsp)
    );

    return rsp;
}

static bool initialize_page_tables(const A2BootInfo* boot)
{
    if (!boot)
    {
        console_write("[PAGING] Missing boot information.\n");
        return false;
    }

    if (!below_four_gb(
            reinterpret_cast<uint64_t>(boot),
            sizeof(A2BootInfo)))
    {
        console_write("[PAGING] Boot information is above 4 GiB.\n");
        return false;
    }

    if (!below_four_gb(
            boot->memory_map,
            boot->memory_map_size))
    {
        console_write("[PAGING] Memory map is above 4 GiB.\n");
        return false;
    }

    if (boot->framebuffer)
    {
        const uint64_t framebuffer_size =
            static_cast<uint64_t>(boot->framebuffer_pitch) *
            boot->framebuffer_height;

        if (!below_four_gb(
                boot->framebuffer,
                framebuffer_size))
        {
            console_write("[PAGING] Framebuffer is above 4 GiB.\n");
            return false;
        }
    }

    const uint64_t current_rsp = read_current_stack();

    if (current_rsp >= FOUR_GB ||
        current_rsp > FOUR_GB - STACK_SAFETY_MARGIN)
    {
        console_write("[PAGING] Kernel stack is outside the mapped range.\n");
        return false;
    }

    if (!below_four_gb(
            reinterpret_cast<uint64_t>(pml4),
            sizeof(pml4)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(pdpt),
            sizeof(pdpt)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(page_directories),
            sizeof(page_directories)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(user_page_tables),
            sizeof(user_page_tables)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(user_stack_page_table),
            sizeof(user_stack_page_table)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(user_memory),
            sizeof(user_memory)) ||
        !below_four_gb(
            reinterpret_cast<uint64_t>(user_stack),
            sizeof(user_stack)))
    {
        console_write("[PAGING] Paging structures are outside the mapped range.\n");
        return false;
    }

    uint64_t cr4 = 0;

    __asm__ __volatile__(
        "mov %%cr4, %0"
        : "=r"(cr4)
    );

    if (cr4 & (1ULL << 12))
    {
        console_write("[PAGING] Five-level paging is active.\n");
        return false;
    }

    for (unsigned i = 0; i < 512; ++i)
    {
        pml4[i] = 0;
        pdpt[i] = 0;
        user_stack_page_table[i] = 0;
    }

    for (unsigned table = 0; table < USER_PAGE_TABLE_COUNT; ++table)
    {
        for (unsigned i = 0; i < 512; ++i)
            user_page_tables[table][i] = 0;
    }

    for (unsigned d = 0; d < 4; ++d)
    {
        for (unsigned i = 0; i < 512; ++i)
            page_directories[d][i] = 0;
    }

    const uint64_t table_flags =
        PAGE_PRESENT | PAGE_WRITABLE;

    pml4[0] =
        reinterpret_cast<uint64_t>(pdpt) |
        table_flags;

    /*
     * Build the original identity map for the first 4 GiB.
     */
    for (unsigned d = 0; d < 4; ++d)
    {
        pdpt[d] =
            reinterpret_cast<uint64_t>(page_directories[d]) |
            table_flags;

        for (unsigned i = 0; i < 512; ++i)
        {
            const uint64_t physical =
                static_cast<uint64_t>(d) * ONE_GB +
                static_cast<uint64_t>(i) * TWO_MB;

            page_directories[d][i] =
                physical |
                PAGE_PRESENT |
                PAGE_WRITABLE |
                PAGE_HUGE;
        }
    }

    /*
     * The user image begins at 0x40000000 and occupies
     * eight consecutive 2 MiB page-directory regions.
     */
    pdpt[1] |= PAGE_USER;

    for (uint64_t table = 0; table < USER_PAGE_TABLE_COUNT; ++table)
    {
        page_directories[1][table] =
            reinterpret_cast<uint64_t>(user_page_tables[table]) |
            PAGE_PRESENT |
            PAGE_WRITABLE |
            PAGE_USER;

        /*
         * Each page table maps one 2 MiB virtual region.
         * Its backing pages are the contiguous user_memory buffer.
         */
        for (uint64_t i = 0; i < 512; ++i)
        {
            const uint64_t page_index = table * 512 + i;

            user_page_tables[table][i] =
                reinterpret_cast<uint64_t>(
                    user_memory + page_index * PAGE_SIZE
                ) |
                PAGE_PRESENT |
                PAGE_WRITABLE |
                PAGE_USER;
        }
    }

    /*
     * The stack starts immediately after the 16 MiB image,
     * at 0x41000000. It occupies its own 2 MiB page-table region.
     */
    page_directories[1][USER_PAGE_TABLE_COUNT] =
        reinterpret_cast<uint64_t>(user_stack_page_table) |
        PAGE_PRESENT |
        PAGE_WRITABLE |
        PAGE_USER;

    /*
     * Preserve supervisor-only identity mappings in unused stack
     * pages. Only the first USER_STACK_PAGE_COUNT pages point to
     * the user stack buffer.
     */
    for (unsigned i = 0; i < 512; ++i)
    {
        const uint64_t physical =
            ONE_GB + USER_SIZE +
            static_cast<uint64_t>(i) * PAGE_SIZE;

        user_stack_page_table[i] =
            physical |
            PAGE_PRESENT |
            PAGE_WRITABLE;
    }

    for (uint64_t i = 0; i < USER_STACK_PAGE_COUNT; ++i)
    {
        user_stack_page_table[i] =
            reinterpret_cast<uint64_t>(
                user_stack + i * PAGE_SIZE
            ) |
            PAGE_PRESENT |
            PAGE_WRITABLE |
            PAGE_USER;
    }

    /*
     * Allow user access through the upper-level entries.
     * Individual supervisor-only pages remain protected
     * by their leaf PAGE_USER bit.
     */
    pml4[0] |= PAGE_USER;

    /*
     * Disable global pages before replacing CR3.
     */
    cr4 &= ~(1ULL << 7);

    __asm__ __volatile__(
        "mov %0, %%cr4"
        :
        : "r"(cr4)
        : "memory"
    );

    const uint64_t new_cr3 =
        reinterpret_cast<uint64_t>(pml4);

    __asm__ __volatile__(
        "mov %0, %%cr3"
        :
        : "r"(new_cr3)
        : "memory"
    );

    uint64_t cr0 = 0;

    __asm__ __volatile__(
        "mov %%cr0, %0"
        : "=r"(cr0)
    );

    cr0 |= (1ULL << 16);

    __asm__ __volatile__(
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );

    return true;
}

bool initialize_userspace(const A2BootInfo* boot)
{
    if (paging_ready)
        return true;

    console_write("[RING3] Initializing userspace memory...\n");

    for (uint64_t i = 0; i < USER_SIZE; ++i)
        user_memory[i] = 0;

    for (uint64_t i = 0; i < USER_STACK_SIZE; ++i)
        user_stack[i] = 0;

    console_write("[RING3] Building user page tables...\n");

    if (!initialize_page_tables(boot))
        return false;

    paging_ready = true;

    console_write("[RING3] User address space initialized.\n");

    return true;
}

bool run_user_elf(
    const uint8_t* elf,
    uint64_t elf_size,
    uint64_t* exit_code
)
{
    if (!paging_ready)
    {
        console_write("[RING3] Userspace is not initialized.\n");
        return false;
    }

    if (!elf || elf_size < 64)
    {
        console_write("[ELF] Invalid ELF image.\n");
        return false;
    }

    if (elf[0] != 0x7F ||
        elf[1] != 'E' ||
        elf[2] != 'L' ||
        elf[3] != 'F' ||
        elf[4] != 2 ||
        elf[5] != 1 ||
        elf[6] != 1)
    {
        console_write("[ELF] Invalid ELF64 header.\n");
        return false;
    }

    if (read16(elf + 16) != 2 ||
        read16(elf + 18) != 62)
    {
        console_write("[ELF] Expected x86-64 ET_EXEC executable.\n");
        return false;
    }

    const uint64_t entry = read64(elf + 24);
    const uint64_t phoff = read64(elf + 32);

    const uint16_t ehsize = read16(elf + 52);
    const uint16_t phentsize = read16(elf + 54);
    const uint16_t phnum = read16(elf + 56);

    if (ehsize < 64 || phentsize < 56 || phnum == 0)
    {
        console_write("[ELF] Invalid program header table.\n");
        return false;
    }

    if (phoff > elf_size ||
        static_cast<uint64_t>(phnum) >
            (elf_size - phoff) / phentsize)
    {
        console_write("[ELF] Program header table is out of bounds.\n");
        return false;
    }

    for (uint64_t i = 0; i < USER_SIZE; ++i)
        user_memory[i] = 0;

    for (uint64_t i = 0; i < USER_STACK_SIZE; ++i)
        user_stack[i] = 0;

    bool loaded_segment = false;
    bool entry_executable = false;

    for (uint16_t i = 0; i < phnum; ++i)
    {
        const uint8_t* ph =
            elf + phoff +
            static_cast<uint64_t>(i) * phentsize;

        const uint32_t type = read32(ph);

        if (type == 2 || type == 3)
        {
            console_write("[ELF] Dynamic executables are unsupported.\n");
            return false;
        }

        if (type != 1)
            continue;

        const uint32_t flags = read32(ph + 4);
        const uint64_t offset = read64(ph + 8);
        const uint64_t virtual_address = read64(ph + 16);
        const uint64_t file_size = read64(ph + 32);
        const uint64_t memory_size = read64(ph + 40);

        if (memory_size == 0 || file_size > memory_size)
        {
            console_write("[ELF] Invalid PT_LOAD segment size.\n");
            return false;
        }

        if (offset > elf_size ||
            file_size > elf_size - offset)
        {
            console_write("[ELF] Segment data is outside the ELF file.\n");
            return false;
        }

        if (virtual_address < USER_BASE)
        {
            console_write("[ELF] Segment address is below user memory.\n");
            return false;
        }

        const uint64_t relative =
            virtual_address - USER_BASE;

        if (relative >= USER_SIZE ||
            memory_size > USER_SIZE - relative)
        {
            console_write("[ELF] Segment exceeds user memory.\n");
            return false;
        }

        for (uint64_t j = 0; j < file_size; ++j)
            user_memory[relative + j] = elf[offset + j];

        loaded_segment = true;

        if ((flags & 1) &&
            entry >= virtual_address &&
            entry - virtual_address < memory_size)
        {
            entry_executable = true;
        }
    }

    if (!loaded_segment)
    {
        console_write("[ELF] No loadable segments found.\n");
        return false;
    }

    if (!entry_executable)
    {
        console_write("[ELF] Entry point is not inside an executable segment.\n");
        return false;
    }

    ring3_exit_code = 0;

    console_write("[ELF] Executable loaded.\n");
    console_write("[RING3] Entering userspace...\n");

    x86_64_enter_user(entry, USER_STACK_TOP);

    if (exit_code)
        *exit_code = ::ring3_exit_code;

    return true;
}

bool run_ring3_test(const A2BootInfo* boot)
{
    return initialize_userspace(boot);
}

}
