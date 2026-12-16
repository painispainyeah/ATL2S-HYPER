#include <stdint.h>

#include "../include/atl2s/boot_info.hpp"
#include "console.hpp"

static volatile uint32_t* fb = nullptr;

static uint32_t W = 0;
static uint32_t H = 0;
static uint32_t P = 0;
static uint32_t F = 0;

static unsigned cx = 0;
static unsigned cy = 0;

static constexpr uint32_t BACKGROUND = 0x00101828;
static constexpr uint32_t FOREGROUND = 0xFFFFFFFF;
static constexpr uint32_t CURSOR_COLOR = 0xFFB8D7FF;

static bool cursor_visible = false;

static char* capture_output = nullptr;
static uint32_t capture_capacity = 0;
static uint32_t capture_length = 0;

void console_capture_begin(char* buffer, uint32_t capacity)
{
    capture_output = buffer;
    capture_capacity = capacity;
    capture_length = 0;
    if (capture_output && capture_capacity) capture_output[0] = 0;
}

uint32_t console_capture_end()
{
    const uint32_t result = capture_length;
    capture_output = nullptr;
    capture_capacity = 0;
    capture_length = 0;
    return result;
}


static const uint8_t* glyph(char c)
{
    static const uint8_t blank[7] = {
        0, 0, 0, 0, 0, 0, 0
    };

    static const uint8_t letters[36][7] = {
        {14,17,17,31,17,17,17},
        {30,17,17,30,17,17,30},
        {14,17,16,16,16,17,14},
        {30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31},
        {31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},
        {17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14},
        {7,2,2,2,18,18,12},
        {17,18,20,24,20,18,17},
        {16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},
        {17,25,21,19,17,17,17},
        {14,17,17,17,17,17,14},
        {30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13},
        {30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30},
        {31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14},
        {17,17,17,17,17,10,4},
        {17,17,17,21,21,21,10},
        {17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},
        {31,1,2,4,8,16,31},

        {14,17,19,21,25,17,14},
        {4,12,4,4,4,4,14},
        {14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},
        {2,6,10,18,31,2,2},
        {31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},
        {31,1,2,4,8,8,8},
        {14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14}
    };

    if (c >= 'a' && c <= 'z')
        c -= 32;

    if (c >= 'A' && c <= 'Z')
        return letters[c - 'A'];

    if (c >= '0' && c <= '9')
        return letters[26 + c - '0'];

    switch (c)
    {
        case '-':
        {
            static const uint8_t a[7] = {
                0,0,0,31,0,0,0
            };
            return a;
        }

        case '_':
        {
            static const uint8_t a[7] = {
                0,0,0,0,0,0,31
            };
            return a;
        }

        case '.':
        {
            static const uint8_t a[7] = {
                0,0,0,0,0,12,12
            };
            return a;
        }

        case ':':
        {
            static const uint8_t a[7] = {
                0,12,12,0,12,12,0
            };
            return a;
        }

        case '>':
        {
            static const uint8_t a[7] = {
                16,8,4,2,4,8,16
            };
            return a;
        }

        case '/':
        {
            static const uint8_t a[7] = {
                1,2,2,4,8,8,16
            };
            return a;
        }

        case '!':
        {
            static const uint8_t a[7] = {
                4,4,4,4,4,0,4
            };
            return a;
        }

        case '\'':
        {
            static const uint8_t a[7] = {
                4,4,8,0,0,0,0
            };
            return a;
        }

        case '?':
        {
            static const uint8_t a[7] = {
                14,17,1,2,4,0,4
            };
            return a;
        }

        case ',':
        {
            static const uint8_t a[7] = {
                0,0,0,0,4,4,8
            };
            return a;
        }

        case '(':
        {
            static const uint8_t a[7] = {
                2,4,8,8,8,4,2
            };
            return a;
        }

        case ')':
        {
            static const uint8_t a[7] = {
                8,4,2,2,2,4,8
            };
            return a;
        }

        case '[':
        {
            static const uint8_t a[7] = {
                14,8,8,8,8,8,14
            };
            return a;
        }

        case ']':
        {
            static const uint8_t a[7] = {
                14,2,2,2,2,2,14
            };
            return a;
        }

        case '=':
        {
            static const uint8_t a[7] = {
                0,31,0,31,0,0,0
            };
            return a;
        }

        case '+':
        {
            static const uint8_t a[7] = {
                0,4,4,31,4,4,0
            };
            return a;
        }

        case '*':
        {
            static const uint8_t a[7] = {
                0,17,10,31,10,17,0
            };
            return a;
        }

        case '#':
        {
            static const uint8_t a[7] = {
                10,31,10,10,31,10,0
            };
            return a;
        }

        case '%':
        {
            static const uint8_t a[7] = {
                17,2,4,8,17,0,0
            };
            return a;
        }

        case '"':
        {
            static const uint8_t a[7] = {
                10,10,0,0,0,0,0
            };
            return a;
        }

        case ';':
        {
            static const uint8_t a[7] = {
                0,12,12,0,4,4,8
            };
            return a;
        }

        case ' ':
            return blank;

        default:
            return blank;
    }
}

static constexpr unsigned BACKBUFFER_WIDTH = 1920;
static constexpr unsigned BACKBUFFER_HEIGHT = 1080;
static uint32_t backbuffer[BACKBUFFER_WIDTH * BACKBUFFER_HEIGHT];

/*
 * GOP format 0 stores R, G, B, Reserved bytes in memory.
 * On little-endian x86, a 0x00RRGGBB value is laid out as
 * B, G, R, 00, so format 0 requires an R/B swap.
 *
 * GOP format 1 stores B, G, R, Reserved bytes in memory,
 * which already matches the byte layout of 0x00RRGGBB.
 *
 * PixelBitMask and PixelBltOnly are not handled by this
 * simple 32-bit framebuffer path.
 */
static uint32_t convert_pixel(uint32_t color)
{
    if (F == 0)
        color = (color & 0xFF00FF00u) |
                ((color & 0x000000FFu) << 16) |
                ((color & 0x00FF0000u) >> 16);
    return color;
}

/* Track the smallest rectangle that contains all pending changes. */
static bool dirty_valid = false;
static unsigned dirty_left = 0;
static unsigned dirty_top = 0;
static unsigned dirty_right = 0;
static unsigned dirty_bottom = 0;

static void mark_dirty(unsigned x, unsigned y)
{
    if (!dirty_valid)
    {
        dirty_left = x;
        dirty_top = y;
        dirty_right = x + 1;
        dirty_bottom = y + 1;
        dirty_valid = true;
        return;
    }

    if (x < dirty_left) dirty_left = x;
    if (y < dirty_top) dirty_top = y;
    if (x + 1 > dirty_right) dirty_right = x + 1;
    if (y + 1 > dirty_bottom) dirty_bottom = y + 1;
}

static void mark_full_dirty()
{
    if (!W || !H || W > BACKBUFFER_WIDTH || H > BACKBUFFER_HEIGHT)
        return;

    dirty_left = 0;
    dirty_top = 0;
    dirty_right = W;
    dirty_bottom = H;
    dirty_valid = true;
}

static void pixel(unsigned x, unsigned y, uint32_t color)
{
    if (!fb || x >= W || y >= H) return;
    fb[(y * (P / 4)) + x] = convert_pixel(color);
}

static void pixel_backbuffer(unsigned x, unsigned y, uint32_t color)
{
    if (!fb || x >= W || y >= H) return;
    if (W > BACKBUFFER_WIDTH || H > BACKBUFFER_HEIGHT)
    {
        pixel(x, y, color);
        return;
    }

    backbuffer[y * BACKBUFFER_WIDTH + x] = convert_pixel(color);
    mark_dirty(x, y);
}

static uint32_t mouse_cursor_x = 0;
static uint32_t mouse_cursor_y = 0;
static uint32_t mouse_cursor_scale = 1;
static bool mouse_cursor_visible = false;
static uint32_t old_mouse_cursor_x = 0;
static uint32_t old_mouse_cursor_y = 0;
static uint32_t old_mouse_cursor_scale = 1;
static bool old_mouse_cursor_visible = false;
static bool mouse_cursor_dirty = false;

static void restore_mouse_cursor_background()
{
    if (!old_mouse_cursor_visible || !fb)
        return;

    const uint32_t right = old_mouse_cursor_x + 10 * old_mouse_cursor_scale;
    const uint32_t bottom = old_mouse_cursor_y + 18 * old_mouse_cursor_scale;
    const uint32_t x_end = right < W ? right : W;
    const uint32_t y_end = bottom < H ? bottom : H;
    const unsigned stride = P / 4;

    for (uint32_t y = old_mouse_cursor_y; y < y_end; ++y)
    {
        volatile uint32_t* destination = fb + y * stride;
        const uint32_t* source = backbuffer + y * BACKBUFFER_WIDTH;
        for (uint32_t x = old_mouse_cursor_x; x < x_end; ++x)
            destination[x] = source[x];
    }
}

static void draw_mouse_pointer()
{
    if (!mouse_cursor_visible || !fb)
        return;

    const uint32_t scale = mouse_cursor_scale;
    const uint32_t x = mouse_cursor_x;
    const uint32_t y = mouse_cursor_y;

    const auto fill = [](uint32_t left, uint32_t top,
                         uint32_t width, uint32_t height, uint32_t color)
    {
        for (uint32_t py = top; py < top + height; ++py)
            for (uint32_t px = left; px < left + width; ++px)
                pixel(px, py, color);
    };

    fill(x, y, 2 * scale, 18 * scale, 0x000000);
    fill(x, y, 10 * scale, 2 * scale, 0x000000);
    fill(x + 2 * scale, y + 3 * scale, 2 * scale, 9 * scale, 0xFFFFFF);
    fill(x + 4 * scale, y + 5 * scale, 2 * scale, 8 * scale, 0xFFFFFF);
    fill(x + 6 * scale, y + 7 * scale, 2 * scale, 6 * scale, 0xFFFFFF);
}

void console_present()
{
    if (!fb || W > BACKBUFFER_WIDTH || H > BACKBUFFER_HEIGHT)
        return;

    const bool scene_dirty = dirty_valid;
    if (scene_dirty)
    {
        const unsigned stride = P / 4;
        const unsigned width = dirty_right - dirty_left;

        // Copy only rows touched since the previous present.
        for (unsigned y = dirty_top; y < dirty_bottom; ++y)
        {
            volatile uint32_t* destination =
                fb + y * stride + dirty_left;
            const uint32_t* source =
                backbuffer + y * BACKBUFFER_WIDTH + dirty_left;

            for (unsigned x = 0; x < width; ++x)
                destination[x] = source[x];
        }
        dirty_valid = false;
    }

    // The mouse pointer is an overlay, not part of the backbuffer. Restore
    // its old rectangle from the scene, then draw it at the new coordinates.
    if (scene_dirty || mouse_cursor_dirty)
    {
        restore_mouse_cursor_background();
        draw_mouse_pointer();

        old_mouse_cursor_x = mouse_cursor_x;
        old_mouse_cursor_y = mouse_cursor_y;
        old_mouse_cursor_scale = mouse_cursor_scale;
        old_mouse_cursor_visible = mouse_cursor_visible;
        mouse_cursor_dirty = false;
    }
}

static void fill_cell(
    unsigned x,
    unsigned y,
    uint32_t color
)
{
    for (unsigned yy = 0; yy < 18; ++yy)
    {
        for (unsigned xx = 0; xx < 12; ++xx)
            pixel(x * 12 + xx, y * 18 + yy, color);
    }
}

static void draw(
    char c,
    unsigned x,
    unsigned y
)
{
    const uint8_t* g = glyph(c);

    for (unsigned r = 0; r < 7; ++r)
    {
        for (unsigned col = 0; col < 5; ++col)
        {
            if (g[r] & (1u << (4 - col)))
            {
                for (unsigned yy = 0; yy < 2; ++yy)
                {
                    for (unsigned xx = 0; xx < 2; ++xx)
                    {
                        pixel(
                            x + col * 2 + xx,
                            y + r * 2 + yy,
                            FOREGROUND
                        );
                    }
                }
            }
        }
    }
}

static unsigned columns()
{
    return W / 12;
}

static unsigned rows()
{
    return H / 18;
}

static void draw_cursor()
{
    if (!fb || !columns() || !rows())
        return;

    if (cx >= columns() || cy >= rows())
        return;

    const unsigned x = cx * 12;
    const unsigned y = cy * 18;

    // Underline cursor. It occupies the bottom two pixels
    // of the character cell and does not cover the glyph.
    for (unsigned xx = 1; xx < 11; ++xx)
    {
        pixel(x + xx, y + 15, CURSOR_COLOR);
        pixel(x + xx, y + 16, CURSOR_COLOR);
    }

    cursor_visible = true;
}

static void erase_cursor()
{
    if (!cursor_visible || !fb)
        return;

    const unsigned x = cx * 12;
    const unsigned y = cy * 18;

    for (unsigned xx = 1; xx < 11; ++xx)
    {
        pixel(x + xx, y + 15, BACKGROUND);
        pixel(x + xx, y + 16, BACKGROUND);
    }

    cursor_visible = false;
}

void console_init(const A2BootInfo* boot_info)
{
    if (boot_info &&
        boot_info->framebuffer &&
        boot_info->framebuffer_width &&
        boot_info->framebuffer_height)
    {
        fb = reinterpret_cast<volatile uint32_t*>(
            static_cast<uintptr_t>(boot_info->framebuffer)
        );

        W = boot_info->framebuffer_width;
        H = boot_info->framebuffer_height;
        P = boot_info->framebuffer_pitch;
        F = boot_info->framebuffer_format;
    }

    if (W <= BACKBUFFER_WIDTH && H <= BACKBUFFER_HEIGHT)
    {
        for (unsigned y = 0; y < H; ++y)
        {
            uint32_t* row = backbuffer + y * BACKBUFFER_WIDTH;
            for (unsigned x = 0; x < W; ++x)
                row[x] = convert_pixel(BACKGROUND);
        }
        mark_full_dirty();
    }

    console_clear();
}

void console_clear()
{
    if (capture_output)
    {
        capture_length = 0;
        if (capture_capacity) capture_output[0] = 0;
        return;
    }
    cursor_visible = false;

    if (fb)
    {
        const uint32_t background_pixel = convert_pixel(BACKGROUND);

        for (unsigned y = 0; y < H; ++y)
        {
            volatile uint32_t* row = fb + y * (P / 4);
            for (unsigned x = 0; x < W; ++x)
                row[x] = background_pixel;
        }

        if (W <= BACKBUFFER_WIDTH && H <= BACKBUFFER_HEIGHT)
        {
            for (unsigned y = 0; y < H; ++y)
            {
                uint32_t* row = backbuffer + y * BACKBUFFER_WIDTH;
                for (unsigned x = 0; x < W; ++x)
                    row[x] = background_pixel;
            }
            mark_full_dirty();
        }
    }

    cx = 0;
    cy = 0;

    draw_cursor();
}

void console_set_cursor(uint32_t x, uint32_t y)
{
    erase_cursor();

    const unsigned max_columns = columns();
    const unsigned max_rows = rows();

    if (!max_columns || !max_rows)
        return;

    if (x >= max_columns)
        x = max_columns - 1;

    if (y >= max_rows)
        y = max_rows - 1;

    cx = x;
    cy = y;

    draw_cursor();
}

void console_set_mouse_cursor(
    uint32_t x,
    uint32_t y,
    uint32_t scale,
    bool visible
)
{
    if (scale < 1)
        scale = 1;
    if (scale > 2)
        scale = 2;

    if (W && x >= W)
        x = W - 1;
    if (H && y >= H)
        y = H - 1;

    mouse_cursor_x = x;
    mouse_cursor_y = y;
    mouse_cursor_scale = scale;
    mouse_cursor_visible = visible;
    mouse_cursor_dirty = true;
}

uint32_t console_get_columns()
{
    return columns();
}

uint32_t console_get_rows()
{
    return rows();
}

void console_put(char c)
{
    if (capture_output)
    {
        if (capture_length + 1 < capture_capacity)
        {
            capture_output[capture_length++] = c;
            capture_output[capture_length] = 0;
        }
        return;
    }

    if (!fb)
        return;

    const unsigned cols = columns();
    const unsigned total_rows = rows();

    if (!cols || !total_rows)
        return;

    erase_cursor();

        if (c == 13)
    {
        cx = 0;
        draw_cursor();
        return;
    }

        if (c == 10)
    {
        cx = 0;

        if (++cy >= total_rows)
        {
            console_clear();
            cy = 0;
        }

        draw_cursor();
        return;
    }

    if (c == '\b')
    {
        if (cx)
        {
            --cx;
            fill_cell(cx, cy, BACKGROUND);
        }

        draw_cursor();
        return;
    }

    draw(c, cx * 12, cy * 18);

    ++cx;

    if (cx >= cols)
    {
        cx = 0;

        if (++cy >= total_rows)
        {
            console_clear();
            cy = 0;
        }
    }

    draw_cursor();
}

void console_write(const char* text)
{
    if (!text)
        return;

    while (*text)
        console_put(*text++);
}

uint32_t console_get_width()
{
    return W;
}

uint32_t console_get_height()
{
    return H;
}

void console_fill_rect(
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint32_t color
)
{
    if (!fb || !width || !height || x >= W || y >= H)
        return;

    uint64_t right = static_cast<uint64_t>(x) + width;
    uint64_t bottom = static_cast<uint64_t>(y) + height;

    if (right > W) right = W;
    if (bottom > H) bottom = H;

    if (W > BACKBUFFER_WIDTH || H > BACKBUFFER_HEIGHT)
    {
        const uint32_t converted = convert_pixel(color);
        const unsigned stride = P / 4;

        for (uint32_t py = y; py < bottom; ++py)
        {
            volatile uint32_t* row = fb + py * stride;
            for (uint32_t px = x; px < right; ++px)
                row[px] = converted;
        }
        return;
    }

    const uint32_t converted = convert_pixel(color);
    for (uint32_t py = y; py < bottom; ++py)
    {
        uint32_t* row = backbuffer + py * BACKBUFFER_WIDTH;
        for (uint32_t px = x; px < right; ++px)
            row[px] = converted;
    }

    mark_dirty(x, y);
    mark_dirty(static_cast<unsigned>(right - 1),
               static_cast<unsigned>(bottom - 1));
}

static void draw_color(
    char c,
    unsigned x,
    unsigned y,
    uint32_t color
)
{
    const uint8_t* g = glyph(c);

    for (unsigned r = 0; r < 7; ++r)
    {
        for (unsigned col = 0; col < 5; ++col)
        {
            if (g[r] & (1u << (4 - col)))
            {
                for (unsigned yy = 0; yy < 2; ++yy)
                    for (unsigned xx = 0; xx < 2; ++xx)
                        pixel_backbuffer(x + col * 2 + xx, y + r * 2 + yy, color);
            }
        }
    }
}

void console_draw_text(
    const char* text,
    uint32_t x,
    uint32_t y,
    uint32_t color
)
{
    if (!text || !fb || x >= W || y >= H)
        return;

    const uint32_t origin_x = x;

    while (*text)
    {
        const char c = *text++;

        if (c == 10)
        {
            x = origin_x;
            y += 18;
            continue;
        }

        if (c == 13)
        {
            x = origin_x;
            continue;
        }

        draw_color(c, x, y, color);
        x += 12;

        if (x >= W)
        {
            x = origin_x;
            y += 18;
        }

        if (y >= H)
            break;
    }
}

static void surface_pixel(
    const uint64_t* pages,
    uint32_t page_count,
    uint32_t width,
    uint32_t height,
    uint32_t x,
    uint32_t y,
    uint32_t color
)
{
    if (!pages || x >= width || y >= height) return;
    const uint64_t offset =
        (static_cast<uint64_t>(y) * width + x) * sizeof(uint32_t);
    const uint32_t page_index = static_cast<uint32_t>(offset / 4096);
    if (page_index >= page_count) return;
    auto* page = reinterpret_cast<uint32_t*>(
        static_cast<uintptr_t>(pages[page_index])
    );
    page[(offset % 4096) / sizeof(uint32_t)] = color;
}

void console_surface_fill_rect(
    const uint64_t* pages,
    uint32_t page_count,
    uint32_t surface_width,
    uint32_t surface_height,
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint32_t color
)
{
    if (!pages || !width || !height || x >= surface_width || y >= surface_height)
        return;

    uint64_t right = static_cast<uint64_t>(x) + width;
    uint64_t bottom = static_cast<uint64_t>(y) + height;
    if (right > surface_width) right = surface_width;
    if (bottom > surface_height) bottom = surface_height;

    for (uint32_t py = y; py < bottom; ++py)
    {
        const uint64_t first =
            (static_cast<uint64_t>(py) * surface_width + x) * sizeof(uint32_t);
        uint32_t page_index = static_cast<uint32_t>(first / 4096);
        uint32_t page_offset = static_cast<uint32_t>((first % 4096) / 4);
        uint32_t px = x;

        while (px < right && page_index < page_count)
        {
            auto* row = reinterpret_cast<uint32_t*>(
                static_cast<uintptr_t>(pages[page_index])
            );
            const uint32_t available = 1024 - page_offset;
            const uint32_t remaining = static_cast<uint32_t>(right - px);
            const uint32_t run = available < remaining ? available : remaining;
            for (uint32_t i = 0; i < run; ++i)
                row[page_offset + i] = color;
            px += run;
            ++page_index;
            page_offset = 0;
        }
    }
}

void console_surface_draw_text(
    const uint64_t* pages,
    uint32_t page_count,
    uint32_t surface_width,
    uint32_t surface_height,
    const char* text,
    uint32_t x,
    uint32_t y,
    uint32_t color
)
{
    if (!pages || !text) return;
    const uint32_t origin_x = x;

    while (*text && y < surface_height)
    {
        const char c = *text++;
        if (c == '\n')
        {
            x = origin_x;
            y += 18;
            continue;
        }
        if (c == '\r')
        {
            x = origin_x;
            continue;
        }

        const uint8_t* g = glyph(c);
        for (unsigned row = 0; row < 7; ++row)
        {
            for (unsigned col = 0; col < 5; ++col)
            {
                if (!(g[row] & (1u << (4 - col)))) continue;
                for (unsigned yy = 0; yy < 2; ++yy)
                    for (unsigned xx = 0; xx < 2; ++xx)
                        surface_pixel(
                            pages, page_count, surface_width, surface_height,
                            x + col * 2 + xx, y + row * 2 + yy, color
                        );
            }
        }

        x += 12;
        if (x >= surface_width)
        {
            x = origin_x;
            y += 18;
        }
    }
}

void console_blit_surface(
    const uint64_t* pages,
    uint32_t page_count,
    uint32_t surface_width,
    uint32_t surface_height,
    uint32_t x,
    uint32_t y
)
{
    if (!pages || !fb || x >= W || y >= H) return;

    uint32_t copy_width = surface_width;
    uint32_t copy_height = surface_height;
    if (copy_width > W - x) copy_width = W - x;
    if (copy_height > H - y) copy_height = H - y;

    for (uint32_t sy = 0; sy < copy_height; ++sy)
    {
        for (uint32_t sx = 0; sx < copy_width; ++sx)
        {
            const uint64_t offset =
                (static_cast<uint64_t>(sy) * surface_width + sx) * 4;
            const uint32_t page_index = static_cast<uint32_t>(offset / 4096);
            if (page_index >= page_count) continue;
            const auto* page = reinterpret_cast<const uint32_t*>(
                static_cast<uintptr_t>(pages[page_index])
            );
            const uint32_t color = page[(offset % 4096) / 4];
            pixel_backbuffer(x + sx, y + sy, color);
        }
    }
}
