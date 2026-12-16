#include <stdint.h>
#include <stddef.h>

#include "atl2s/compositor.hpp"
#include "atl2s/physical_memory.hpp"
#include "console.hpp"

namespace ATL2S::Compositor
{
    static constexpr uint32_t PAGE_SIZE = 4096;
    static constexpr uint32_t MAX_WIDTH = 1920;
    static constexpr uint32_t MAX_HEIGHT = 1080;
    static constexpr uint32_t APP_WIDTH = 640;
    static constexpr uint32_t APP_HEIGHT = 400;
    static constexpr uint32_t TITLE_HEIGHT = 24;
    static constexpr uint32_t BORDER = 2;
    static constexpr uint32_t MAX_SURFACE_PAGES =
        (MAX_WIDTH * MAX_HEIGHT * sizeof(uint32_t) + PAGE_SIZE - 1) / PAGE_SIZE;

    struct Window
    {
        uint64_t pid;
        uint64_t z_order;
        uint32_t x;
        uint32_t y;
        uint32_t width;
        uint32_t height;
        uint32_t page_count;
        bool active;
        bool visible;
        bool desktop;
        char title[24];
        uint64_t pages[MAX_SURFACE_PAGES];
    };

    static Window windows[MAX_WINDOWS];
    static uint64_t next_z_order = 1;
    static uint64_t focused_pid = 0;
    static bool initialized = false;

    static uint32_t screen_width()
    {
        uint32_t width = console_get_width();
        if (width > MAX_WIDTH) width = MAX_WIDTH;
        return width;
    }

    static uint32_t screen_height()
    {
        uint32_t height = console_get_height();
        if (height > MAX_HEIGHT) height = MAX_HEIGHT;
        return height;
    }

    static bool contains_ashell(const char* name)
    {
        if (!name) return false;
        for (unsigned i = 0; i + 5 < 24 && name[i]; ++i)
        {
            if (name[i] == 'a' && name[i + 1] == 's' &&
                name[i + 2] == 'h' && name[i + 3] == 'e' &&
                name[i + 4] == 'l' && name[i + 5] == 'l')
                return true;
        }
        return false;
    }

    static void copy_title(char* output, const char* name)
    {
        if (!output) return;
        const char* base = name ? name : "application";
        for (unsigned i = 0; name && name[i]; ++i)
            if (name[i] == '/' && name[i + 1])
                base = name + i + 1;

        unsigned i = 0;
        while (base[i] && i + 1 < 24)
        {
            if (base[i] == '.') break;
            output[i] = base[i];
            ++i;
        }
        output[i] = 0;
        if (!i)
        {
            const char fallback[] = "application";
            for (i = 0; fallback[i] && i + 1 < 24; ++i)
                output[i] = fallback[i];
            output[i] = 0;
        }
    }

    static Window* find_window(uint64_t pid)
    {
        for (unsigned i = 0; i < MAX_WINDOWS; ++i)
            if (windows[i].active && windows[i].pid == pid)
                return &windows[i];
        return nullptr;
    }

    static void release_surface(Window& window)
    {
        for (uint32_t i = 0; i < window.page_count; ++i)
            ATL2S::Memory::release_page(window.pages[i]);
        window.page_count = 0;
        window.width = 0;
        window.height = 0;
    }

    bool create_window(uint64_t pid, const char* process_name)
    {
        if (!pid || !ATL2S::Memory::is_initialized())
            return false;
        if (find_window(pid))
            return true;

        Window* window = nullptr;
        for (unsigned i = 0; i < MAX_WINDOWS; ++i)
        {
            if (!windows[i].active)
            {
                window = &windows[i];
                break;
            }
        }
        if (!window)
            return false;

        const bool desktop = contains_ashell(process_name);
        const uint32_t width = desktop ? screen_width() : APP_WIDTH;
        const uint32_t height = desktop ? screen_height() : APP_HEIGHT;
        if (!width || !height || width > MAX_WIDTH || height > MAX_HEIGHT)
            return false;

        const uint64_t bytes =
            static_cast<uint64_t>(width) * height * sizeof(uint32_t);
        const uint32_t pages = static_cast<uint32_t>(
            (bytes + PAGE_SIZE - 1) / PAGE_SIZE
        );
        if (!pages || pages > MAX_SURFACE_PAGES)
            return false;

        window->pid = pid;
        window->z_order = 0;
        window->x = desktop ? 0 : 72 + static_cast<uint32_t>((pid % 5) * 44);
        window->y = desktop ? 0 : 48 + static_cast<uint32_t>((pid % 5) * 36);
        window->width = width;
        window->height = height;
        window->page_count = 0;
        window->desktop = desktop;
        window->visible = true;
        window->active = false;
        copy_title(window->title, process_name);

        for (uint32_t i = 0; i < pages; ++i)
        {
            const uint64_t page = ATL2S::Memory::allocate_page();
            if (!page)
            {
                release_surface(*window);
                window->pid = 0;
                window->active = false;
                return false;
            }
            window->pages[window->page_count++] = page;
        }

        window->active = true;
        if (!desktop)
        {
            window->z_order = next_z_order++;
            if (!focused_pid) focused_pid = pid;
        }
        else
        {
            focused_pid = pid;
        }
        initialized = true;
        return true;
    }

    void destroy_window(uint64_t pid)
    {
        Window* window = find_window(pid);
        if (!window) return;

        const bool was_focused = focused_pid == pid;
        release_surface(*window);
        window->active = false;
        window->visible = false;
        window->pid = 0;
        window->title[0] = 0;
        window->z_order = 0;

        if (was_focused)
        {
            focused_pid = 0;
            uint64_t newest = 0;
            for (unsigned i = 0; i < MAX_WINDOWS; ++i)
            {
                if (windows[i].active && !windows[i].desktop &&
                    windows[i].visible && windows[i].z_order >= newest)
                {
                    newest = windows[i].z_order;
                    focused_pid = windows[i].pid;
                }
            }
        }
    }

    int64_t draw_batch(uint64_t pid, const DrawCommand* commands, uint64_t count)
    {
        Window* window = find_window(pid);
        if (!window || !commands || !count || count > MAX_DRAW_COMMANDS)
            return -22;

        for (uint64_t i = 0; i < count; ++i)
        {
            const DrawCommand& command = commands[i];
            if (command.type == DRAW_RECT)
            {
                console_surface_fill_rect(
                    window->pages, window->page_count,
                    window->width, window->height,
                    command.x, command.y, command.width, command.height,
                    command.color
                );
            }
            else if (command.type == DRAW_TEXT)
            {
                bool terminated = false;
                for (unsigned j = 0; j < sizeof(command.text); ++j)
                {
                    if (!command.text[j])
                    {
                        terminated = true;
                        break;
                    }
                }
                if (!terminated)
                    return -14;

                console_surface_draw_text(
                    window->pages, window->page_count,
                    window->width, window->height,
                    command.text, command.x, command.y, command.color
                );
            }
            else
            {
                return -22;
            }
        }
        return static_cast<int64_t>(count);
    }

    uint64_t snapshot(WindowInfo* output, uint64_t capacity)
    {
        if (!output || !capacity) return 0;
        uint64_t count = 0;
        for (unsigned i = 0; i < MAX_WINDOWS && count < capacity; ++i)
        {
            const Window& window = windows[i];
            if (!window.active) continue;

            WindowInfo& item = output[count++];
            item.pid = window.pid;
            item.x = window.x;
            item.y = window.y;
            item.width = window.width;
            item.height = window.height;
            item.flags = (window.visible ? 1u : 0u) |
                         (window.pid == focused_pid ? 2u : 0u) |
                         (window.desktop ? 4u : 0u);
            item.reserved = static_cast<uint32_t>(window.z_order);
            for (unsigned j = 0; j < sizeof(item.title); ++j)
                item.title[j] = window.title[j];
        }
        return count;
    }

    int64_t update_window(uint64_t pid, uint32_t x, uint32_t y, uint32_t flags)
    {
        Window* window = find_window(pid);
        if (!window || window->desktop)
            return -3;

        window->visible = (flags & 1u) != 0;
        if (flags & 2u)
        {
            window->z_order = next_z_order++;
            focused_pid = pid;
        }

        const uint32_t outer_height = window->height + TITLE_HEIGHT + BORDER;
        const uint32_t max_x = screen_width() > window->width
            ? screen_width() - window->width : 0;
        const uint32_t max_y = screen_height() > outer_height
            ? screen_height() - outer_height : 0;
        window->x = x > max_x ? max_x : x;
        window->y = y > max_y ? max_y : y;
        return 0;
    }

    static void draw_window_frame(const Window& window)
    {
        const uint32_t outer_height = window.height + TITLE_HEIGHT + BORDER;
        const uint32_t title_color =
            window.pid == focused_pid ? 0x000080 : 0x00606060;
        const uint32_t edge = 0x00FFFFFF;
        const uint32_t shadow = 0x00404040;

        console_fill_rect(window.x, window.y,
                          window.width, outer_height, shadow);
        console_fill_rect(window.x + 1, window.y + 1,
                          window.width - 2, outer_height - 2, edge);
        console_fill_rect(window.x + BORDER, window.y + BORDER,
                          window.width - BORDER * 2, TITLE_HEIGHT,
                          title_color);
        console_draw_text(window.title,
                          window.x + 9, window.y + 8, 0x00FFFFFF);
        console_fill_rect(window.x + BORDER,
                          window.y + TITLE_HEIGHT + BORDER,
                          window.width - BORDER * 2,
                          window.height, 0x000000);
    }

    void present()
    {
        if (!initialized) return;
        console_fill_rect(0, 0, screen_width(), screen_height(), 0x00202020);

        // The desktop is always the bottom layer, independent of process
        // launch order. All ordinary application windows are composited
        // above it from back to front.
        for (unsigned i = 0; i < MAX_WINDOWS; ++i)
        {
            const Window& window = windows[i];
            if (window.active && window.visible && window.desktop)
                console_blit_surface(window.pages, window.page_count,
                                     window.width, window.height,
                                     window.x, window.y);
        }

        uint64_t previous_z = 0;
        for (unsigned drawn = 0; drawn < MAX_WINDOWS; ++drawn)
        {
            const Window* next = nullptr;
            for (unsigned i = 0; i < MAX_WINDOWS; ++i)
            {
                const Window& candidate = windows[i];
                if (!candidate.active || !candidate.visible ||
                    candidate.desktop || candidate.z_order <= previous_z)
                    continue;
                if (!next || candidate.z_order < next->z_order)
                    next = &candidate;
            }
            if (!next) break;

            draw_window_frame(*next);
            console_blit_surface(next->pages, next->page_count,
                                 next->width, next->height,
                                 next->x + BORDER,
                                 next->y + TITLE_HEIGHT + BORDER);
            previous_z = next->z_order;
        }

        console_present();
    }
}
