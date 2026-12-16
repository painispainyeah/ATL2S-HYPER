#pragma once

#include <stdint.h>

struct A2BootInfo;

namespace ATL2S::Memory
{
    // Initializes a page-frame allocator from the UEFI memory map passed
    // through A2BP. Only conventional-memory pages below the current 4 GiB
    // identity-map ceiling are managed.
    bool initialize(const A2BootInfo* boot);

    // Returns a zero-filled, page-aligned physical address. The current
    // HYPER identity map makes the returned address directly dereferenceable.
    uint64_t allocate_page();

    // Releases a page previously returned by allocate_page().
    void release_page(uint64_t physical_address);

    uint64_t free_page_count();
    bool is_initialized();
}
