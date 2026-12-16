#include <stdint.h>
#include <stddef.h>

#include "atl2s/graphics_surface.hpp"
#include "atl2s/physical_memory.hpp"
#include "atl2s/process.hpp"
#include "console.hpp"

namespace ATL2S::Graphics
{
    static constexpr uint32_t MAX_WIDTH = 1920;
    static constexpr uint32_t MAX_HEIGHT = 1080;
    static constexpr uint32_t MAX_SURFACES = 32;
    static constexpr uint32_t MAX_PROCESSES = 16;
    static constexpr uint32_t PAGE_SIZE = 4096;
    static constexpr uint32_t MAX_SURFACE_PAGES =
        (MAX_WIDTH * MAX_HEIGHT * 4 + PAGE_SIZE - 1) / PAGE_SIZE;

    struct Surface
    {
        uint64_t pid;
        uint64_t pages[MAX_SURFACE_PAGES];
        uint32_t page_count;
        uint32_t width, height;
        uint32_t x, y, z;
        uint32_t layer;
        uint32_t frame_x, frame_y, frame_width, frame_height;
        char title[24];
        bool visible;
        bool allocated;
        bool maximized;
        uint32_t restore_x, restore_y, restore_width, restore_height;
        uint32_t restore_frame_x, restore_frame_y, restore_frame_width, restore_frame_height;
    };

    struct ProcessGraphics
    {
        uint64_t pid;
        uint32_t active_layer;
    };

    static Surface surfaces[MAX_SURFACES]{};
    static ProcessGraphics process_graphics[MAX_PROCESSES]{};
    static uint64_t desktop_pid = 0;
    static uint32_t next_z = 1;
    static uint32_t composite_row[MAX_WIDTH];
    static bool scene_dirty = true;

    static ProcessGraphics* process_state(uint64_t pid)
    {
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
            if (process_graphics[i].pid == pid) return &process_graphics[i];
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
            if (!process_graphics[i].pid)
            {
                process_graphics[i].pid = pid;
                process_graphics[i].active_layer = 0;
                return &process_graphics[i];
            }
        return nullptr;
    }

    static void reset_surface(Surface& surface)
    {
        surface.pid = 0;
        for (unsigned i = 0; i < MAX_SURFACE_PAGES; ++i)
            surface.pages[i] = 0;
        surface.page_count = 0;
        surface.width = surface.height = 0;
        surface.x = surface.y = surface.z = 0;
        surface.layer = 0;
        surface.frame_x = surface.frame_y = 0;
        surface.frame_width = surface.frame_height = 0;
        for (unsigned i = 0; i < sizeof(surface.title); ++i)
            surface.title[i] = 0;
        surface.visible = false;
        surface.allocated = false;
        surface.maximized = false;
        surface.restore_x = surface.restore_y = 0;
        surface.restore_width = surface.restore_height = 0;
        surface.restore_frame_x = surface.restore_frame_y = 0;
        surface.restore_frame_width = surface.restore_frame_height = 0;
    }

    static Surface* find(uint64_t pid, uint32_t layer)
    {
        for (unsigned i = 0; i < MAX_SURFACES; ++i)
            if (surfaces[i].allocated && surfaces[i].pid == pid &&
                surfaces[i].layer == layer)
                return &surfaces[i];
        return nullptr;
    }

    static uint32_t* pixel_pointer(Surface& surface, uint64_t index)
    {
        const uint64_t page = index / (PAGE_SIZE / sizeof(uint32_t));
        const uint64_t offset = index % (PAGE_SIZE / sizeof(uint32_t));
        if (page >= surface.page_count) return nullptr;
        return reinterpret_cast<uint32_t*>(surface.pages[page]) + offset;
    }

    static bool allocate_surface(Surface& surface, uint64_t pid,
                                 uint32_t layer, uint32_t width,
                                 uint32_t height)
    {
        if (!pid || !width || !height || width > MAX_WIDTH ||
            height > MAX_HEIGHT || layer > 1)
            return false;

        const uint64_t bytes = static_cast<uint64_t>(width) * height * 4;
        const uint32_t pages = static_cast<uint32_t>(
            (bytes + PAGE_SIZE - 1) / PAGE_SIZE);
        if (!pages || pages > MAX_SURFACE_PAGES) return false;

        reset_surface(surface);
        surface.pid = pid;
        surface.layer = layer;
        surface.width = width;
        surface.height = height;
        surface.visible = true;

        for (uint32_t i = 0; i < pages; ++i)
        {
            surface.pages[i] = ATL2S::Memory::allocate_page();
            if (!surface.pages[i])
            {
                for (uint32_t j = 0; j < i; ++j)
                    ATL2S::Memory::release_page(surface.pages[j]);
                reset_surface(surface);
                return false;
            }
            ++surface.page_count;
        }

        surface.allocated = true;
        scene_dirty = true;

        return true;
    }

    static uint32_t automatic_window_index = 0;

    static Surface* ensure_layer(uint64_t pid, uint32_t layer)
    {
        if (!pid || layer > 1) return nullptr;
        if (Surface* existing = find(pid, layer)) return existing;

        Surface* slot = nullptr;
        for (unsigned i = 0; i < MAX_SURFACES; ++i)
            if (!surfaces[i].allocated) { slot = &surfaces[i]; break; }
        if (!slot) return nullptr;

        const uint32_t display_width =
            console_get_width() && console_get_width() <= MAX_WIDTH
                ? console_get_width() : MAX_WIDTH;
        const uint32_t display_height =
            console_get_height() && console_get_height() <= MAX_HEIGHT
                ? console_get_height() : MAX_HEIGHT;

        // The registered desktop owns the full-screen surface. Every other
        // process gets a real window by default, before its first draw call.
        // This makes applications windowed even if the desktop has not yet
        // had a chance to issue configure_window after spawning them.
        uint32_t w = display_width;
        uint32_t h = display_height;
        if (pid != desktop_pid && layer == 0)
        {
            w = display_width > 800 ? 720 :
                (display_width > 360 ? display_width - 80 : display_width);
            h = display_height > 560 ? 460 :
                (display_height > 300 ? display_height - 100 : display_height);
            if (w < 280) w = display_width;
            if (h < 180) h = display_height;
        }
        else if (pid != desktop_pid && layer == 1)
        {
            Surface* base = find(pid, 0);
            if (base) { w = base->width; h = base->height; }
        }

        if (!allocate_surface(*slot, pid, layer, w, h))
            return nullptr;

        if (pid != desktop_pid && layer == 0)
        {
            const uint32_t frame_width = w + 6;
            const uint32_t frame_height = h + 28;
            const uint32_t cascade = (automatic_window_index++ % 8) * 24;
            uint32_t frame_x = display_width > frame_width
                ? (display_width - frame_width) / 2 + cascade : 0;
            uint32_t frame_y = display_height > frame_height
                ? (display_height - frame_height) / 2 + cascade : 0;
            if (frame_width >= display_width)
                frame_x = 0;
            else if (frame_x + frame_width > display_width)
                frame_x = display_width - frame_width;
            if (frame_height >= display_height)
                frame_y = 0;
            else if (frame_y + frame_height > display_height)
                frame_y = display_height - frame_height;

            slot->x = frame_x + 3;
            slot->y = frame_y + 25;
            slot->frame_x = frame_x;
            slot->frame_y = frame_y;
            slot->frame_width = frame_width;
            slot->frame_height = frame_height;
            slot->z = next_z++;

            ATL2S::Process::ProcessInfo info[16]{};
            const uint64_t count = ATL2S::Process::snapshot(info, 16);
            const char* title = "Application";
            for (uint64_t i = 0; i < count && i < 16; ++i)
            {
                if (info[i].pid == pid && info[i].name[0])
                {
                    title = info[i].name;
                    break;
                }
            }
            unsigned i = 0;
            while (title[i] && i + 1 < sizeof(slot->title))
            {
                slot->title[i] = title[i];
                ++i;
            }
            slot->title[i] = 0;
        }

        return slot;
    }

    static Surface* ensure(uint64_t pid)
    {
        ProcessGraphics* state = process_state(pid);
        if (!state) return nullptr;
        return ensure_layer(pid, state->active_layer);
    }

    static void set_pixel(Surface& surface, uint32_t x, uint32_t y,
                          uint32_t color)
    {
        if (x >= surface.width || y >= surface.height) return;
        uint32_t* pixel = pixel_pointer(
            surface, static_cast<uint64_t>(y) * surface.width + x);
        if (pixel) *pixel = 0xFF000000u | (color & 0x00FFFFFFu);
    }

    bool fill_rect(uint64_t pid, uint32_t x, uint32_t y,
                   uint32_t width, uint32_t height, uint32_t color)
    {
        Surface* surface = ensure(pid);
        if (!surface || !width || !height ||
            x >= surface->width || y >= surface->height)
            return false;

        uint64_t right = static_cast<uint64_t>(x) + width;
        uint64_t bottom = static_cast<uint64_t>(y) + height;
        if (right > surface->width) right = surface->width;
        if (bottom > surface->height) bottom = surface->height;

        for (uint32_t py = y; py < bottom; ++py)
            for (uint32_t px = x; px < right; ++px)
                set_pixel(*surface, px, py, color);
        scene_dirty = true;
        return true;
    }

    static const uint8_t* glyph(char c)
    {
        static const uint8_t blank[7] = {};
        static const uint8_t letters[36][7] = {
            {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
            {14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
            {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
            {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
            {14,4,4,4,4,4,14},{7,2,2,2,18,18,12},
            {17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
            {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},
            {14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
            {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
            {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
            {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},
            {17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
            {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
            {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},
            {14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
            {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
            {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
            {14,17,17,14,17,17,14},{14,17,17,15,1,1,14}
        };
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
        if (c >= '0' && c <= '9') return letters[26 + c - '0'];
        static const uint8_t dash[7] = {0,0,0,31,0,0,0};
        static const uint8_t underscore[7] = {0,0,0,0,0,0,31};
        static const uint8_t dot[7] = {0,0,0,0,0,12,12};
        static const uint8_t colon[7] = {0,12,12,0,12,12,0};
        static const uint8_t slash[7] = {1,2,2,4,8,8,16};
        static const uint8_t question[7] = {14,17,1,2,4,0,4};
        switch (c)
        {
            case '-': return dash;
            case '_': return underscore;
            case '.': return dot;
            case ':': return colon;
            case '/': return slash;
            case '?': return question;
            default: return blank;
        }
    }

    bool draw_text(uint64_t pid, const char* value,
                   uint32_t x, uint32_t y, uint32_t color)
    {
        Surface* surface = ensure(pid);
        if (!surface || !value) return false;
        const uint32_t origin = x;
        if (*value) scene_dirty = true;
        while (*value && y < surface->height)
        {
            const char c = *value++;
            if (c == '\n') { x = origin; y += 18; continue; }
            if (c == '\r') { x = origin; continue; }
            const uint8_t* rows = glyph(c);
            for (uint32_t row = 0; row < 7; ++row)
                for (uint32_t col = 0; col < 5; ++col)
                    if (rows[row] & (1u << (4 - col)))
                        for (uint32_t yy = 0; yy < 2; ++yy)
                            for (uint32_t xx = 0; xx < 2; ++xx)
                                set_pixel(*surface, x + col * 2 + xx,
                                          y + row * 2 + yy, color);
            x += 12;
            if (x + 12 > surface->width) { x = origin; y += 18; }
        }
        return true;
    }

    bool set_layer(uint64_t pid, uint32_t layer)
    {
        if (layer > 1) return false;
        ProcessGraphics* state = process_state(pid);
        if (!state) return false;
        state->active_layer = layer;
        return ensure_layer(pid, layer) != nullptr;
    }

    void clear_layer(uint64_t pid, uint32_t layer)
    {
        Surface* surface = ensure_layer(pid, layer);
        if (!surface) return;
        for (uint64_t i = 0; i < static_cast<uint64_t>(surface->width) *
                                  surface->height; ++i)
        {
            uint32_t* pixel = pixel_pointer(*surface, i);
            if (pixel) *pixel = 0;
        }
        scene_dirty = true;
    }

    bool register_desktop(uint64_t pid)
    {
        if (!pid || (desktop_pid && desktop_pid != pid)) return false;
        desktop_pid = pid;
        scene_dirty = true;
        return true;
    }

    uint64_t pointer_event(uint32_t x, uint32_t y, uint8_t buttons,
                           uint8_t previous_buttons, int32_t dx, int32_t dy)
    {
        static uint64_t dragging_pid = 0;
        if (!desktop_pid) return 0;
        const bool pressed = (buttons & 1u) && !(previous_buttons & 1u);
        const bool released = !(buttons & 1u) && (previous_buttons & 1u);
        if (released) dragging_pid = 0;
        if (dragging_pid && (buttons & 1u))
        {
            Surface* moving = find(dragging_pid, 0);
            if (moving)
            {
                const int64_t nx = static_cast<int64_t>(moving->x) + dx;
                const int64_t ny = static_cast<int64_t>(moving->y) + dy;
                const int64_t fx = static_cast<int64_t>(moving->frame_x) + dx;
                const int64_t fy = static_cast<int64_t>(moving->frame_y) + dy;
                moving->x = nx < 0 ? 0u : static_cast<uint32_t>(nx);
                moving->y = ny < 0 ? 0u : static_cast<uint32_t>(ny);
                moving->frame_x = fx < 0 ? 0u : static_cast<uint32_t>(fx);
                moving->frame_y = fy < 0 ? 0u : static_cast<uint32_t>(fy);
                scene_dirty = true;
                return dragging_pid;
            }
            dragging_pid = 0;
        }
        if (!pressed) return 0;
        Surface* target = nullptr;
        for (unsigned i = 0; i < MAX_SURFACES; ++i)
        {
            Surface& candidate = surfaces[i];
            if (!candidate.allocated || !candidate.visible || candidate.layer != 0 ||
                candidate.pid == desktop_pid) continue;
            const uint32_t left = candidate.frame_x, top = candidate.frame_y;
            if (x < left || y < top || x >= left + candidate.frame_width ||
                y >= top + candidate.frame_height) continue;
            if (!target || candidate.z > target->z) target = &candidate;
        }
        if (!target) return desktop_pid;
        target->z = next_z++;
        const uint32_t left = target->frame_x, top = target->frame_y;
        const uint32_t local_x = x - left, local_y = y - top;
        const uint32_t from_right = target->frame_width - local_x;
        if (local_y < 25 && from_right >= 7 && from_right <= 23)
            target->visible = false; // close
        else if (local_y < 25 && from_right >= 26 && from_right <= 42)
        {
                if (!target->maximized)
                {
                    target->restore_x=target->x; target->restore_y=target->y;
                    target->restore_width=target->width; target->restore_height=target->height;
                    target->restore_frame_x=target->frame_x; target->restore_frame_y=target->frame_y;
                    target->restore_frame_width=target->frame_width; target->restore_frame_height=target->frame_height;
                    target->x=0; target->y=0; target->frame_x=0; target->frame_y=0;
                    target->frame_width=console_get_width(); target->frame_height=console_get_height();
                    target->maximized=true;
                }
                else
                {
                    target->x=target->restore_x; target->y=target->restore_y;
                    target->width=target->restore_width; target->height=target->restore_height;
                    target->frame_x=target->restore_frame_x; target->frame_y=target->restore_frame_y;
                    target->frame_width=target->restore_frame_width; target->frame_height=target->restore_frame_height;
                    target->maximized=false;
                }
        }
        else if (local_y < 25 && from_right >= 45 && from_right <= 61)
            target->visible = false; // minimize
        else if (local_y < 25)
        {
            dragging_pid = target->pid;
        }
        scene_dirty = true;
        return target->visible ? target->pid : desktop_pid;
    }

    bool configure_window(uint64_t caller_pid, uint64_t target_pid,
                          const WindowConfig& config)
    {
        if (!caller_pid || caller_pid != desktop_pid || !target_pid ||
            config.width == 0 || config.height == 0 ||
            config.width > MAX_WIDTH || config.height > MAX_HEIGHT ||
            config.frame_width < config.width ||
            config.frame_height < config.height)
            return false;

        Surface* surface = find(target_pid, 0);
        if (!surface)
        {
            for (unsigned i = 0; i < MAX_SURFACES; ++i)
                if (!surfaces[i].allocated) { surface = &surfaces[i]; break; }
            if (!surface || !allocate_surface(*surface, target_pid, 0,
                                               config.width, config.height))
                return false;
        }
        else if (surface->width != config.width ||
                 surface->height != config.height)
        {
            for (uint32_t i = 0; i < surface->page_count; ++i)
                ATL2S::Memory::release_page(surface->pages[i]);
            reset_surface(*surface);
            if (!allocate_surface(*surface, target_pid, 0,
                                  config.width, config.height))
                return false;
        }

        surface->x = config.x;
        surface->y = config.y;
        surface->frame_x = config.frame_x;
        surface->frame_y = config.frame_y;
        surface->frame_width = config.frame_width;
        surface->frame_height = config.frame_height;
        surface->z = config.z ? config.z : next_z++;
        surface->visible = config.visible != 0;
        for (unsigned i = 0; i < sizeof(surface->title); ++i)
            surface->title[i] = config.title[i];
        surface->title[sizeof(surface->title) - 1] = 0;
        scene_dirty = true;
        return true;
    }

    static void draw_window_frame(const Surface& surface, bool active)
    {
        const uint32_t x = surface.frame_x;
        const uint32_t y = surface.frame_y;
        const uint32_t w = surface.frame_width;
        const uint32_t h = surface.frame_height;
        if (!w || !h) return;

        console_fill_rect(x, y, w, 3, 0xFFFFFF);
        console_fill_rect(x, y, 3, h, 0xFFFFFF);
        console_fill_rect(x + 3, y + 3, w - 6, 22,
                          active ? 0x0A246A : 0x808080);
        console_fill_rect(x + w - 3, y, 3, h, 0x404040);
        console_fill_rect(x, y + h - 3, w, 3, 0x404040);

        console_draw_text(surface.title, x + 10, y + 9, 0xFFFFFF);

        const uint32_t by = y + 6;
        for (unsigned button = 0; button < 3; ++button)
        {
            const uint32_t bx = x + w - 23 - button * 19;
            console_fill_rect(bx, by, 16, 15, 0xC0C0C0);
            console_fill_rect(bx, by, 16, 2, 0xFFFFFF);
            console_fill_rect(bx, by, 2, 15, 0xFFFFFF);
            console_fill_rect(bx + 14, by, 2, 15, 0x404040);
            console_fill_rect(bx, by + 13, 16, 2, 0x404040);

            if (button == 0)
            {
                for (unsigned i = 0; i < 7; ++i)
                {
                    console_fill_rect(bx + 4 + i, by + 4 + i, 2, 2, 0x000000);
                    console_fill_rect(bx + 10 - i, by + 4 + i, 2, 2, 0x000000);
                }
            }
            else if (button == 1)
            {
                console_fill_rect(bx + 4, by + 3, 8, 2, 0x000000);
                console_fill_rect(bx + 4, by + 3, 2, 8, 0x000000);
                console_fill_rect(bx + 10, by + 3, 2, 8, 0x000000);
                console_fill_rect(bx + 4, by + 9, 8, 2, 0x000000);
            }
            else
                console_fill_rect(bx + 4, by + 10, 8, 2, 0x000000);
        }
    }

    // Copy a surface row in page-sized spans instead of resolving the
    // backing page for every individual pixel. Surfaces are physically
    // non-contiguous, but each page contains 1024 consecutive 32-bit pixels.
    static void compose_surface_row(const Surface& surface, uint32_t row,
                                    uint32_t width)
    {
        uint64_t pixel_index = static_cast<uint64_t>(row) * surface.width;
        uint32_t output = 0;
        while (output < width)
        {
            const uint64_t page_index = pixel_index / (PAGE_SIZE / sizeof(uint32_t));
            const uint32_t page_offset = static_cast<uint32_t>(
                pixel_index % (PAGE_SIZE / sizeof(uint32_t)));
            const uint32_t available = (PAGE_SIZE / sizeof(uint32_t)) - page_offset;
            const uint32_t count = (width - output < available)
                ? width - output : available;

            if (page_index < surface.page_count && surface.pages[page_index])
            {
                const uint32_t* source =
                    reinterpret_cast<const uint32_t*>(surface.pages[page_index]) +
                    page_offset;
                for (uint32_t i = 0; i < count; ++i)
                    composite_row[output + i] = source[i];
            }
            else
            {
                for (uint32_t i = 0; i < count; ++i)
                    composite_row[output + i] = 0;
            }

            pixel_index += count;
            output += count;
        }
    }

    void present(uint64_t current_pid)
    {
        Surface* current = ensure_layer(current_pid, 0);
        if (current && current_pid == desktop_pid)
        {
            current->x = 0;
            current->y = 0;
            current->z = 0;
            current->visible = true;
            ensure_layer(current_pid, 1);
        }

        if (!scene_dirty)
        {
            console_present();
            return;
        }

        // The desktop surface is an opaque, full-screen background. It is
        // composited first (z=0), so clearing the physical framebuffer here
        // is redundant and used to add two full-screen memory passes.
        // Keep the fallback for boot/debug paths where no desktop exists.
        Surface* desktop_background = desktop_pid ? find(desktop_pid, 0) : nullptr;
        if (!desktop_background || !desktop_background->visible ||
            desktop_background->width < console_get_width() ||
            desktop_background->height < console_get_height())
            console_clear();

        Surface* ordered[MAX_SURFACES]{};
        unsigned count = 0;
        for (unsigned i = 0; i < MAX_SURFACES; ++i)
            if (surfaces[i].allocated && surfaces[i].visible &&
                surfaces[i].layer == 0)
                ordered[count++] = &surfaces[i];

        for (unsigned i = 0; i < count; ++i)
            for (unsigned j = i + 1; j < count; ++j)
                if (ordered[j]->z < ordered[i]->z)
                {
                    Surface* swap = ordered[i];
                    ordered[i] = ordered[j];
                    ordered[j] = swap;
                }

        uint32_t highest_z = 0;
        for (unsigned i = 0; i < count; ++i)
            if (ordered[i]->pid != desktop_pid && ordered[i]->z > highest_z)
                highest_z = ordered[i]->z;

        for (unsigned s = 0; s < count; ++s)
        {
            Surface& surface = *ordered[s];
            if (surface.x >= console_get_width() ||
                surface.y >= console_get_height())
                continue;
            uint32_t draw_width = surface.width;
            uint32_t draw_height = surface.height;
            if (draw_width > console_get_width() - surface.x)
                draw_width = console_get_width() - surface.x;
            if (draw_height > console_get_height() - surface.y)
                draw_height = console_get_height() - surface.y;

            for (uint32_t row = 0; row < draw_height; ++row)
            {
                compose_surface_row(surface, row, draw_width);
                console_blit_row(surface.x, surface.y + row,
                                 draw_width, composite_row);
            }

            if (surface.pid != desktop_pid)
                draw_window_frame(surface, surface.z == highest_z);
        }

        Surface* overlay = find(desktop_pid, 1);
        if (overlay && overlay->visible)
        {
            const uint32_t draw_width =
                overlay->width < console_get_width()
                    ? overlay->width : console_get_width();
            const uint32_t draw_height =
                overlay->height < console_get_height()
                    ? overlay->height : console_get_height();
            for (uint32_t row = 0; row < draw_height; ++row)
            {
                compose_surface_row(*overlay, row, draw_width);
                console_blit_row(0, row, draw_width, composite_row);
            }
        }

        console_present();
        scene_dirty = false;
    }

    void destroy(uint64_t pid)
    {
        for (unsigned i = 0; i < MAX_SURFACES; ++i)
        {
            Surface& surface = surfaces[i];
            if (!surface.allocated || surface.pid != pid) continue;
            for (uint32_t j = 0; j < surface.page_count; ++j)
                ATL2S::Memory::release_page(surface.pages[j]);
            reset_surface(surface);
        }
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
            if (process_graphics[i].pid == pid)
                process_graphics[i].pid = 0, process_graphics[i].active_layer = 0;
        if (desktop_pid == pid) desktop_pid = 0;
        scene_dirty = true;
    }

    uint32_t width(uint64_t pid)
    {
        Surface* surface = ensure(pid);
        return surface ? surface->width : console_get_width();
    }

    uint32_t height(uint64_t pid)
    {
        Surface* surface = ensure(pid);
        return surface ? surface->height : console_get_height();
    }
}
