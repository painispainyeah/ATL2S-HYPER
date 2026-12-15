#include <stdint.h>

#include "atl2s/keyboard.hpp"

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ __volatile__(
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

static const char normal_map[128] =
{
    0, 27,
    '1','2','3','4','5','6','7','8','9','0',
    '-','=','\b','\t',

    'q','w','e','r','t','y','u','i','o','p',
    '[',']','\n',0,

    'a','s','d','f','g','h','j','k','l',
    ';','\'','`',0,'\\',

    'z','x','c','v','b','n','m',',','.','/',
    0,'*',0,' '
};

static const char shifted_map[128] =
{
    0, 27,
    '!','@','#','$','%','^','&','*','(',')',
    '_','+','\b','\t',

    'Q','W','E','R','T','Y','U','I','O','P',
    '{','}','\n',0,

    'A','S','D','F','G','H','J','K','L',
    ':','"','~',0,'|',

    'Z','X','C','V','B','N','M','<','>','?',
    0,'*',0,' '
};

static bool left_shift = false;
static bool right_shift = false;
static bool control = false;
static bool extended = false;

static bool shift_active()
{
    return left_shift || right_shift;
}

char keyboard_getchar()
{
    for (;;)
    {
        if (!(inb(0x64) & 1))
            continue;

        uint8_t scan = inb(0x60);

        if (scan == 0xE0)
        {
            extended = true;
            continue;
        }

        const bool released = (scan & 0x80) != 0;
        const uint8_t code = scan & 0x7F;

        if (extended)
        {
            extended = false;

            if (code == 0x1D)
            {
                control = !released;
                continue;
            }

            if (released)
                continue;

            switch (code)
            {
                case 0x48:
                    return static_cast<char>(ATL2S_KEY_UP);

                case 0x50:
                    return static_cast<char>(ATL2S_KEY_DOWN);

                case 0x4B:
                    return static_cast<char>(ATL2S_KEY_LEFT);

                case 0x4D:
                    return static_cast<char>(ATL2S_KEY_RIGHT);

                case 0x47:
                    return static_cast<char>(ATL2S_KEY_HOME);

                case 0x4F:
                    return static_cast<char>(ATL2S_KEY_END);

                case 0x53:
                    return static_cast<char>(ATL2S_KEY_DELETE);

                default:
                    continue;
            }
        }

        if (code == 0x2A)
        {
            left_shift = !released;
            continue;
        }

        if (code == 0x36)
        {
            right_shift = !released;
            continue;
        }

        if (code == 0x1D)
        {
            control = !released;
            continue;
        }

        if (released || code >= 128)
            continue;

        char value = shift_active()
            ? shifted_map[code]
            : normal_map[code];

        if (!value)
            continue;

        if (control)
        {
            if (value >= 'a' && value <= 'z')
                return static_cast<char>(value - 'a' + 1);

            if (value >= 'A' && value <= 'Z')
                return static_cast<char>(value - 'A' + 1);
        }

        return value;
    }
}