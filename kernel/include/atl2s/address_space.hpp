#pragma once

#include <stdint.h>

namespace ATL2S::Arch
{
    static constexpr uint64_t USER_ADDRESS_BASE = 0x40000000ULL;
    static constexpr uint64_t USER_IMAGE_SIZE = 0x01000000ULL;
    static constexpr uint64_t USER_STACK_BASE =
        USER_ADDRESS_BASE + USER_IMAGE_SIZE;
    static constexpr uint64_t USER_STACK_SIZE = 0x00040000ULL;
    static constexpr uint64_t USER_STACK_TOP =
        USER_STACK_BASE + USER_STACK_SIZE;
    static constexpr uint64_t PROCESS_KERNEL_STACK_BASE = 0x50000000ULL;
    static constexpr uint64_t PROCESS_KERNEL_STACK_SIZE = 0x4000ULL;
    static constexpr uint64_t PROCESS_KERNEL_STACK_TOP =
        PROCESS_KERNEL_STACK_BASE + 4096ULL + PROCESS_KERNEL_STACK_SIZE;

    static constexpr uint64_t USER_IMAGE_PAGE_COUNT =
        USER_IMAGE_SIZE / 4096ULL;
    static constexpr uint64_t USER_STACK_PAGE_COUNT =
        USER_STACK_SIZE / 4096ULL;
    static constexpr uint64_t PROCESS_KERNEL_STACK_PAGE_COUNT =
        PROCESS_KERNEL_STACK_SIZE / 4096ULL;

    struct AddressSpace
    {
        uint64_t pml4;
        uint64_t pdpt;
        uint64_t page_directories[4];
        uint64_t image_page_tables[8];
        uint64_t stack_page_table;
        uint64_t kernel_stack_page_table;
        uint64_t image_frames[USER_IMAGE_PAGE_COUNT];
        uint64_t stack_frames[USER_STACK_PAGE_COUNT];
        uint64_t kernel_stack_frames[PROCESS_KERNEL_STACK_PAGE_COUNT];
        uint64_t entry;
        bool initialized;
    };

    bool address_space_create(AddressSpace* space);
    void address_space_destroy(AddressSpace* space);
    bool address_space_load_elf(
        AddressSpace* space,
        const uint8_t* image,
        uint64_t image_size
    );
    void address_space_activate(const AddressSpace* space);
    uint64_t address_space_cr3(const AddressSpace* space);
    bool address_space_user_range(
        const AddressSpace* space,
        uint64_t address,
        uint64_t length
    );
}
