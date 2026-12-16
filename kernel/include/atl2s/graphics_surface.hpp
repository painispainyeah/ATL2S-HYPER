#pragma once
#include <stdint.h>

namespace ATL2S::Graphics
{
    struct WindowConfig
    {
        uint32_t x, y, width, height;
        uint32_t frame_x, frame_y, frame_width, frame_height;
        uint32_t z, visible;
        char title[24];
    };

    bool fill_rect(uint64_t pid, uint32_t x, uint32_t y,
                   uint32_t width, uint32_t height, uint32_t color);
    bool draw_text(uint64_t pid, const char* text,
                   uint32_t x, uint32_t y, uint32_t color);
    bool set_layer(uint64_t pid, uint32_t layer);
    void clear_layer(uint64_t pid, uint32_t layer);
    bool register_desktop(uint64_t pid);
    uint64_t pointer_event(uint32_t x, uint32_t y, uint8_t buttons,\n                           uint8_t previous_buttons, int32_t dx, int32_t dy);\n    bool configure_window(uint64_t caller_pid, uint64_t target_pid,
                          const WindowConfig& config);
    void present(uint64_t current_pid);
    void destroy(uint64_t pid);
    uint32_t width(uint64_t pid);
    uint32_t height(uint64_t pid);
}
