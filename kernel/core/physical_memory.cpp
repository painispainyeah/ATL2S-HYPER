#include <stdint.h>
#include <stddef.h>

#include "atl2s/boot_info.hpp"
#include "atl2s/physical_memory.hpp"

namespace ATL2S::Memory
{
    static constexpr uint64_t PAGE_SIZE = 4096;
    static constexpr uint64_t MAX_PHYSICAL = 0x100000000ULL;
    static constexpr uint64_t PAGE_COUNT = MAX_PHYSICAL / PAGE_SIZE;
    static constexpr uint64_t BITMAP_BYTES = PAGE_COUNT / 8;
    static constexpr uint64_t RESERVED_LOW_MEMORY = 0x08000000ULL;
    static constexpr uint32_t EFI_CONVENTIONAL_MEMORY = 7;

    // A set bit means the frame is available. Keeping the bitmap in kernel
    // BSS means it is automatically excluded from the UEFI conventional map.
    alignas(16) static uint8_t free_bitmap[BITMAP_BYTES];
    static uint64_t free_count = 0;
    static uint64_t allocation_hint = RESERVED_LOW_MEMORY / PAGE_SIZE;
    static bool ready = false;

    static inline uint64_t irq_save()
    {
        uint64_t flags;
        __asm__ __volatile__("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        return flags;
    }

    static inline void irq_restore(uint64_t flags)
    {
        if (flags & (1ULL << 9))
            __asm__ __volatile__("sti" ::: "memory");
    }

    static inline bool bit_is_free(uint64_t page)
    {
        return (free_bitmap[page >> 3] & (1u << (page & 7))) != 0;
    }

    static inline void set_free(uint64_t page)
    {
        const uint8_t mask = static_cast<uint8_t>(1u << (page & 7));
        uint8_t& slot = free_bitmap[page >> 3];
        if (!(slot & mask))
        {
            slot |= mask;
            ++free_count;
        }
    }

    static inline void set_used(uint64_t page)
    {
        const uint8_t mask = static_cast<uint8_t>(1u << (page & 7));
        uint8_t& slot = free_bitmap[page >> 3];
        if (slot & mask)
        {
            slot &= static_cast<uint8_t>(~mask);
            --free_count;
        }
    }

    bool initialize(const A2BootInfo* boot)
    {
        if (!boot || boot->signature != A2BT_SIGNATURE ||
            boot->version != A2BP_VERSION ||
            boot->descriptor_size < 40 ||
            !boot->memory_map || !boot->memory_map_size ||
            boot->memory_map_size % boot->descriptor_size != 0)
            return false;

        const uint64_t flags = irq_save();
        for (uint64_t i = 0; i < BITMAP_BYTES; ++i)
            free_bitmap[i] = 0;
        free_count = 0;

        const uint8_t* map = reinterpret_cast<const uint8_t*>(boot->memory_map);
        const uint64_t descriptor_count =
            boot->memory_map_size / boot->descriptor_size;

        for (uint64_t i = 0; i < descriptor_count; ++i)
        {
            const uint8_t* descriptor = map + i * boot->descriptor_size;
            uint32_t type;
            uint64_t physical_start, page_count;
            type = static_cast<uint32_t>(descriptor[0]) |
                   (static_cast<uint32_t>(descriptor[1]) << 8) |
                   (static_cast<uint32_t>(descriptor[2]) << 16) |
                   (static_cast<uint32_t>(descriptor[3]) << 24);
            physical_start = 0;
            page_count = 0;
            for (unsigned byte = 0; byte < 8; ++byte)
            {
                physical_start |= static_cast<uint64_t>(descriptor[8 + byte]) << (byte * 8);
                page_count |= static_cast<uint64_t>(descriptor[24 + byte]) << (byte * 8);
            }

            if (type != EFI_CONVENTIONAL_MEMORY || !page_count ||
                physical_start >= MAX_PHYSICAL)
                continue;

            if (page_count > (MAX_PHYSICAL - physical_start) / PAGE_SIZE)
                page_count = (MAX_PHYSICAL - physical_start) / PAGE_SIZE;

            uint64_t first = (physical_start + PAGE_SIZE - 1) / PAGE_SIZE;
            uint64_t end = first + page_count;
            const uint64_t reserved_end = RESERVED_LOW_MEMORY / PAGE_SIZE;
            if (first < reserved_end)
                first = reserved_end;

            for (uint64_t page = first; page < end; ++page)
                set_free(page);
        }

        // Never hand out the framebuffer even if firmware labels its range
        // conventional (some broken firmware does exactly that).
        if (boot->framebuffer)
        {
            const uint64_t bytes =
                static_cast<uint64_t>(boot->framebuffer_pitch) *
                boot->framebuffer_height;
            const uint64_t first = boot->framebuffer / PAGE_SIZE;
            const uint64_t last = (boot->framebuffer + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
            for (uint64_t page = first; page < last && page < PAGE_COUNT; ++page)
                set_used(page);
        }

        // These physical ranges are deliberately not allocated because
        // each process replaces their identity mappings with private user
        // and kernel-stack mappings in its address space.
        const uint64_t reserved_ranges[][2] = {
            {0x40000000ULL, 0x42000000ULL},
            {0x50000000ULL, 0x50005000ULL}
        };
        for (unsigned range = 0; range < 2; ++range)
        {
            const uint64_t first = reserved_ranges[range][0] / PAGE_SIZE;
            const uint64_t last = reserved_ranges[range][1] / PAGE_SIZE;
            for (uint64_t page = first; page < last; ++page)
                set_used(page);
        }

        allocation_hint = RESERVED_LOW_MEMORY / PAGE_SIZE;
        ready = free_count != 0;
        irq_restore(flags);
        return ready;
    }

    uint64_t allocate_page()
    {
        if (!ready)
            return 0;

        const uint64_t flags = irq_save();
        if (!free_count)
        {
            irq_restore(flags);
            return 0;
        }

        const uint64_t first = allocation_hint;
        uint64_t page = first;
        do
        {
            if (bit_is_free(page))
            {
                set_used(page);
                allocation_hint = page + 1;
                if (allocation_hint >= PAGE_COUNT)
                    allocation_hint = RESERVED_LOW_MEMORY / PAGE_SIZE;

                uint8_t* memory = reinterpret_cast<uint8_t*>(page * PAGE_SIZE);
                for (uint64_t i = 0; i < PAGE_SIZE; ++i)
                    memory[i] = 0;

                irq_restore(flags);
                return page * PAGE_SIZE;
            }

            ++page;
            if (page >= PAGE_COUNT)
                page = RESERVED_LOW_MEMORY / PAGE_SIZE;
        } while (page != first);

        irq_restore(flags);
        return 0;
    }

    void release_page(uint64_t physical_address)
    {
        if (!ready || (physical_address & (PAGE_SIZE - 1)) ||
            physical_address < RESERVED_LOW_MEMORY ||
            physical_address >= MAX_PHYSICAL)
            return;

        const uint64_t flags = irq_save();
        set_free(physical_address / PAGE_SIZE);
        irq_restore(flags);
    }

    uint64_t free_page_count()
    {
        const uint64_t flags = irq_save();
        const uint64_t result = free_count;
        irq_restore(flags);
        return result;
    }

    bool is_initialized()
    {
        return ready;
    }
}
