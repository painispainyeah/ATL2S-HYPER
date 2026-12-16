#pragma once

#include <stdint.h>

namespace ATL2S::Compositor
{
    static constexpr uint32_t DRAW_RECT = 1;
    static constexpr uint32_t DRAW_TEXT = 2;
    static constexpr uint32_t MAX_DRAW_COMMANDS = 2048;
    static constexpr uint32_t MAX_WINDOWS = 16;

    struct DrawCommand
    {
        uint32_t type;
        uint32_t x;
        uint32_t y;
        uint32_t width;
        uint32_t height;
        uint32_t color;
        char text[96];
    };

    // Stable userspace ABI returned by syscall 25.
    struct WindowInfo
    {
        uint64_t pid;
        uint32_t x;
        uint32_t y;
        uint32_t width;
        uint32_t height;
        uint32_t flags; // bit 0 visible, bit 1 focused, bit 2 desktop
        uint32_t reserved;
        char title[24];
    };

    static_assert(sizeof(DrawCommand) == 120, "A2 draw command ABI mismatch");
    static_assert(sizeof(WindowInfo) == 56, "Window info ABI mismatch");

    bool create_window(uint64_t pid, const char* process_name);
    void destroy_window(uint64_t pid);
    int64_t draw_batch(uint64_t pid, const DrawCommand* commands, uint64_t count);
    uint64_t snapshot(WindowInfo* output, uint64_t capacity);
    int64_t update_window(uint64_t pid, uint32_t x, uint32_t y, uint32_t flags);
    void present();
}
