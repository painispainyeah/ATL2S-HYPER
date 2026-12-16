#include <stdint.h>
#include "mouse.hpp"

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
}

static bool wait_write()
{
    for (uint32_t i = 0; i < 100000; ++i)
        if (!(inb(0x64) & 2))
            return true;
    return false;
}

static bool wait_read()
{
    for (uint32_t i = 0; i < 100000; ++i)
        if (inb(0x64) & 1)
            return true;
    return false;
}

static bool mouse_command(uint8_t command)
{
    if (!wait_write()) return false;
    outb(0x64, 0xD4);
    if (!wait_write()) return false;
    outb(0x60, command);
    if (!wait_read()) return false;
    return inb(0x60) == 0xFA;
}

static bool initialized = false;
static uint8_t packet[3];
static uint8_t packet_index = 0;

bool mouse_init()
{
    if (!wait_write()) return false;
    outb(0x64, 0xA8); // Enable auxiliary device port.

    if (!wait_write()) return false;
    outb(0x64, 0x20); // Read controller configuration byte.
    if (!wait_read()) return false;
    uint8_t config = inb(0x60);

    config &= static_cast<uint8_t>(~0x02); // Polling, no IRQ12.
    config &= static_cast<uint8_t>(~0x20); // Enable auxiliary clock.

    if (!wait_write()) return false;
    outb(0x64, 0x60);
    if (!wait_write()) return false;
    outb(0x60, config);

    if (!mouse_command(0xF6)) return false; // Defaults.
    // Raise the standard PS/2 reporting rate from 100 Hz to 200 Hz.
    if (!mouse_command(0xF3) || !mouse_command(200)) return false;
    if (!mouse_command(0xF4)) return false; // Streaming mode.

    packet_index = 0;
    initialized = true;
    return true;
}

bool mouse_poll(int32_t* dx, int32_t* dy, uint8_t* buttons)
{
    if (!initialized || !dx || !dy || !buttons)
        return false;

    bool event = false;

    // Drain pending auxiliary bytes, but never consume keyboard bytes.
    for (unsigned count = 0; count < 64; ++count)
    {
        const uint8_t status = inb(0x64);
        if (!(status & 1) || !(status & 0x20))
            break;

        const uint8_t value = inb(0x60);

        if (packet_index == 0 && !(value & 0x08))
            continue;

        packet[packet_index++] = value;

        if (packet_index == 3)
        {
            packet_index = 0;

            if (packet[0] & 0xC0)
                continue; // Ignore overflow packets.

            *buttons = packet[0] & 0x07;
            // Several packets can arrive between user-space polls. Accumulate
            // movement instead of keeping only the last packet and silently
            // throwing away the rest of the cursor motion.
            *dx += static_cast<int8_t>(packet[1]);
            *dy -= static_cast<int8_t>(packet[2]);
            event = true;
        }
    }

    return event;
}
