#pragma once
#include <stdint.h>
#define A2BT_SIGNATURE 0x54423241u
#define A2BP_VERSION 1u
#define A2_PLATFORM_HYPER 2u
#define A2_BOOT_UEFI 2u
#pragma pack(push, 1)
struct A2BootInfo {
    uint32_t signature, version, platform, boot_mode;
    uint64_t memory_map, memory_map_size, descriptor_size;
    uint32_t descriptor_version, reserved;
    uint64_t framebuffer;
    uint32_t framebuffer_width, framebuffer_height, framebuffer_pitch, framebuffer_format;
};
#pragma pack(pop)
static_assert(sizeof(A2BootInfo) == 72, "A2BP v1 structure must remain 72 bytes");
