#include <stdint.h>

#include "atl2s/keyboard.hpp"

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static const char normal_map[128] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\\b','\\t',
    'q','w','e','r','t','y','u','i','o','p','[',']','\\n',0,
    'a','s','d','f','g','h','j','k','l',';','\\'','`',0,'\\\\',
    'z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
};

static const char shifted_map[128] = {
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\\b','\\t',
    'Q','W','E','R','T','Y','U','I','O','P','{','}','\\n',0,
    'A','S','D','F','G','H','J','K','L',':','"','~',0,'|',
    'Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
};

static bool left_shift = false;
static bool right_shift = false;
static bool control = false;
static bool extended = false;

static char decode_key()
{
    const uint8_t status = inb(0x64);
    if (!(status & 1) || (status & 0x20))
        return 0; // Leave auxiliary-device bytes for the mouse driver.

    const uint8_t scan = inb(0x60);

    if (scan == 0xE0)
    {
        extended = true;
        return 0;
    }

    const bool released = (scan & 0x80) != 0;
    const uint8_t code = scan & 0x7F;

    if (extended)
    {
        extended = false;

        if (code == 0x1D)
        {
            control = !released;
            return 0;
        }

        if (released)
            return 0;

        switch (code)
        {
            case 0x48: return static_cast<char>(ATL2S_KEY_UP);
            case 0x50: return static_cast<char>(ATL2S_KEY_DOWN);
            case 0x4B: return static_cast<char>(ATL2S_KEY_LEFT);
            case 0x4D: return static_cast<char>(ATL2S_KEY_RIGHT);
            case 0x47: return static_cast<char>(ATL2S_KEY_HOME);
            case 0x4F: return static_cast<char>(ATL2S_KEY_END);
            case 0x53: return static_cast<char>(ATL2S_KEY_DELETE);
            default: return 0;
        }
    }

    if (code == 0x2A) { left_shift = !released; return 0; }
    if (code == 0x36) { right_shift = !released; return 0; }
    if (code == 0x1D) { control = !released; return 0; }
    if (released || code >= 128)
        return 0;

    char value = (left_shift || right_shift)
        ? shifted_map[code]
        : normal_map[code];

    if (!value)
        return 0;

    if (control)
    {
        if (value >= 'a' && value <= 'z')
            return static_cast<char>(value - 'a' + 1);
        if (value >= 'A' && value <= 'Z')
            return static_cast<char>(value - 'A' + 1);
    }

    return value;
}

char keyboard_pollchar()
{
    return decode_key();
}

char keyboard_getchar()
{
    for (;;)
    {
        const char value = decode_key();
        if (value)
            return value;
        __asm__ __volatile__("pause");
    }
}
