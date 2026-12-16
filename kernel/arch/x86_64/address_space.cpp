#include <stdint.h>
#include <stddef.h>

#include "atl2s/address_space.hpp"
#include "atl2s/physical_memory.hpp"

namespace ATL2S::Arch
{
    static constexpr uint64_t PAGE_SIZE = 4096;
    static constexpr uint64_t TWO_MB = 0x200000;
    static constexpr uint64_t ONE_GB = 0x40000000;
    static constexpr uint64_t PAGE_PRESENT = 1ULL;
    static constexpr uint64_t PAGE_WRITABLE = 2ULL;
    static constexpr uint64_t PAGE_USER = 4ULL;
    static constexpr uint64_t PAGE_HUGE = 1ULL << 7;

    static uint64_t* table(uint64_t physical)
    {
        return reinterpret_cast<uint64_t*>(physical);
    }

    static void clear_space(AddressSpace* space)
    {
        uint8_t* bytes = reinterpret_cast<uint8_t*>(space);
        for (uint64_t i = 0; i < sizeof(AddressSpace); ++i)
            bytes[i] = 0;
    }

    static uint64_t allocate_table()
    {
        return ATL2S::Memory::allocate_page();
    }

    void address_space_destroy(AddressSpace* space)
    {
        if (!space)
            return;

        for (uint64_t i = 0; i < USER_IMAGE_PAGE_COUNT; ++i)
            if (space->image_frames[i])
                ATL2S::Memory::release_page(space->image_frames[i]);

        for (uint64_t i = 0; i < USER_STACK_PAGE_COUNT; ++i)
            if (space->stack_frames[i])
                ATL2S::Memory::release_page(space->stack_frames[i]);

        for (uint64_t i = 0; i < PROCESS_KERNEL_STACK_PAGE_COUNT; ++i)
            if (space->kernel_stack_frames[i])
                ATL2S::Memory::release_page(space->kernel_stack_frames[i]);

        for (unsigned i = 0; i < 8; ++i)
            if (space->image_page_tables[i])
                ATL2S::Memory::release_page(space->image_page_tables[i]);

        if (space->stack_page_table)
            ATL2S::Memory::release_page(space->stack_page_table);
        if (space->kernel_stack_page_table)
            ATL2S::Memory::release_page(space->kernel_stack_page_table);

        for (unsigned i = 0; i < 4; ++i)
            if (space->page_directories[i])
                ATL2S::Memory::release_page(space->page_directories[i]);

        if (space->pdpt)
            ATL2S::Memory::release_page(space->pdpt);
        if (space->pml4)
            ATL2S::Memory::release_page(space->pml4);

        clear_space(space);
    }

    bool address_space_create(AddressSpace* space)
    {
        if (!space || !ATL2S::Memory::is_initialized())
            return false;

        clear_space(space);

        uint64_t* user_directory = nullptr;
        uint64_t* stack_table = nullptr;
        uint64_t* kernel_table = nullptr;

        space->pml4 = allocate_table();
        space->pdpt = allocate_table();
        if (!space->pml4 || !space->pdpt)
            goto failure;

        for (unsigned i = 0; i < 4; ++i)
        {
            space->page_directories[i] = allocate_table();
            if (!space->page_directories[i])
                goto failure;
        }

        for (unsigned i = 0; i < 8; ++i)
        {
            space->image_page_tables[i] = allocate_table();
            if (!space->image_page_tables[i])
                goto failure;
        }

        space->stack_page_table = allocate_table();
        space->kernel_stack_page_table = allocate_table();
        if (!space->stack_page_table || !space->kernel_stack_page_table)
            goto failure;

        for (unsigned i = 0; i < 4; ++i)
        {
            uint64_t* directory = table(space->page_directories[i]);
            table(space->pdpt)[i] =
                space->page_directories[i] |
                PAGE_PRESENT | PAGE_WRITABLE;

            for (unsigned j = 0; j < 512; ++j)
            {
                const uint64_t physical =
                    static_cast<uint64_t>(i) * ONE_GB +
                    static_cast<uint64_t>(j) * TWO_MB;

                directory[j] =
                    physical | PAGE_PRESENT | PAGE_WRITABLE | PAGE_HUGE;
            }
        }

        table(space->pml4)[0] =
            space->pdpt | PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER;
        table(space->pdpt)[1] |= PAGE_USER;

        user_directory = table(space->page_directories[1]);
        for (unsigned i = 0; i < 8; ++i)
        {
            user_directory[i] =
                space->image_page_tables[i] |
                PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER;
        }

        user_directory[8] =
            space->stack_page_table |
            PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER;

        user_directory[128] =
            space->kernel_stack_page_table |
            PAGE_PRESENT | PAGE_WRITABLE;

        stack_table = table(space->stack_page_table);
        for (uint64_t i = 0; i < USER_STACK_PAGE_COUNT; ++i)
        {
            const uint64_t frame = ATL2S::Memory::allocate_page();
            if (!frame)
                goto failure;
            space->stack_frames[i] = frame;
            stack_table[i] = frame |
                PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER;
        }

        kernel_table = table(space->kernel_stack_page_table);
        for (uint64_t i = 0; i < PROCESS_KERNEL_STACK_PAGE_COUNT; ++i)
        {
            const uint64_t frame = ATL2S::Memory::allocate_page();
            if (!frame)
                goto failure;
            space->kernel_stack_frames[i] = frame;
            kernel_table[i + 1] = frame | PAGE_PRESENT | PAGE_WRITABLE;
        }

        space->initialized = true;
        return true;

    failure:
        address_space_destroy(space);
        return false;
    }

    static bool map_image_page(
        AddressSpace* space,
        uint64_t image_page,
        bool writable
    )
    {
        if (image_page >= USER_IMAGE_PAGE_COUNT)
            return false;

        if (!space->image_frames[image_page])
        {
            const uint64_t frame = ATL2S::Memory::allocate_page();
            if (!frame)
                return false;
            space->image_frames[image_page] = frame;
        }

        const uint64_t table_index = image_page / 512;
        const uint64_t entry_index = image_page % 512;
        uint64_t* entries = table(space->image_page_tables[table_index]);

        uint64_t flags = PAGE_PRESENT | PAGE_USER;
        if (writable)
            flags |= PAGE_WRITABLE;

        if (entries[entry_index] & PAGE_WRITABLE)
            flags |= PAGE_WRITABLE;

        entries[entry_index] = space->image_frames[image_page] | flags;
        return true;
    }

    bool address_space_load_elf(
        AddressSpace* space,
        const uint8_t* image,
        uint64_t image_size
    )
    {
        if (!space || !space->initialized || !image || image_size < 64)
            return false;

        if (image[0] != 0x7F || image[1] != 'E' ||
            image[2] != 'L' || image[3] != 'F' ||
            image[4] != 2 || image[5] != 1 || image[6] != 1)
            return false;

        const auto read16 = [](const uint8_t* p) -> uint16_t {
            return static_cast<uint16_t>(p[0]) |
                   (static_cast<uint16_t>(p[1]) << 8);
        };
        const auto read32 = [](const uint8_t* p) -> uint32_t {
            return static_cast<uint32_t>(p[0]) |
                   (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) |
                   (static_cast<uint32_t>(p[3]) << 24);
        };
        const auto read64 = [&](const uint8_t* p) -> uint64_t {
            return static_cast<uint64_t>(read32(p)) |
                   (static_cast<uint64_t>(read32(p + 4)) << 32);
        };

        if (read16(image + 16) != 2 || read16(image + 18) != 62)
            return false;

        const uint64_t entry = read64(image + 24);
        const uint64_t phoff = read64(image + 32);
        const uint16_t ehsize = read16(image + 52);
        const uint16_t phentsize = read16(image + 54);
        const uint16_t phnum = read16(image + 56);

        if (ehsize < 64 || phentsize < 56 || !phnum ||
            phoff > image_size ||
            static_cast<uint64_t>(phnum) > (image_size - phoff) / phentsize)
            return false;

        bool loaded = false;
        bool executable_entry = false;

        for (uint16_t i = 0; i < phnum; ++i)
        {
            const uint8_t* ph =
                image + phoff + static_cast<uint64_t>(i) * phentsize;
            const uint32_t type = read32(ph);

            if (type == 2 || type == 3)
                return false;
            if (type != 1)
                continue;

            const uint32_t flags = read32(ph + 4);
            const uint64_t offset = read64(ph + 8);
            const uint64_t virtual_address = read64(ph + 16);
            const uint64_t file_size = read64(ph + 32);
            const uint64_t memory_size = read64(ph + 40);

            if (!memory_size || file_size > memory_size ||
                offset > image_size || file_size > image_size - offset ||
                virtual_address < USER_ADDRESS_BASE)
                return false;

            const uint64_t relative = virtual_address - USER_ADDRESS_BASE;
            if (relative >= USER_IMAGE_SIZE ||
                memory_size > USER_IMAGE_SIZE - relative)
                return false;

            const uint64_t first_page = relative / PAGE_SIZE;
            const uint64_t last_page =
                (relative + memory_size - 1) / PAGE_SIZE;

            for (uint64_t page = first_page; page <= last_page; ++page)
                if (!map_image_page(space, page, (flags & 2) != 0))
                    return false;

            for (uint64_t byte = 0; byte < file_size; ++byte)
            {
                const uint64_t position = relative + byte;
                const uint64_t page = position / PAGE_SIZE;
                const uint64_t offset_in_page = position % PAGE_SIZE;
                uint8_t* destination = reinterpret_cast<uint8_t*>(
                    space->image_frames[page] + offset_in_page
                );
                *destination = image[offset + byte];
            }

            loaded = true;
            if ((flags & 1) && entry >= virtual_address &&
                entry - virtual_address < memory_size)
                executable_entry = true;
        }

        if (!loaded || !executable_entry)
            return false;

        space->entry = entry;
        return true;
    }

    void address_space_activate(const AddressSpace* space)
    {
        if (!space || !space->initialized)
            return;

        const uint64_t cr3 = space->pml4;
        __asm__ __volatile__("mov %0, %%cr3" :: "r"(cr3) : "memory");
    }

    uint64_t address_space_cr3(const AddressSpace* space)
    {
        return space && space->initialized ? space->pml4 : 0;
    }

    bool address_space_user_range(
        const AddressSpace* space,
        uint64_t address,
        uint64_t length
    )
    {
        if (!space || !space->initialized ||
            address < USER_ADDRESS_BASE || address > USER_STACK_TOP ||
            length > USER_STACK_TOP - address)
            return false;

        if (!length)
            return true;

        const uint64_t end = address + length;
        uint64_t cursor = address;
        while (cursor < end)
        {
            if (cursor < USER_STACK_BASE)
            {
                const uint64_t index =
                    (cursor - USER_ADDRESS_BASE) / PAGE_SIZE;
                if (index >= USER_IMAGE_PAGE_COUNT || !space->image_frames[index])
                    return false;
            }
            else
            {
                const uint64_t index =
                    (cursor - USER_STACK_BASE) / PAGE_SIZE;
                if (index >= USER_STACK_PAGE_COUNT || !space->stack_frames[index])
                    return false;
            }

            cursor = (cursor & ~(PAGE_SIZE - 1)) + PAGE_SIZE;
        }
        return true;
    }
}
