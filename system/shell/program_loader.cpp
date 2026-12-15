
#include <stdint.h>
#include <stddef.h>

#include "../../kernel/core/console.hpp"
#include "../../kernel/drivers/storage/a2fs.hpp"

static uint8_t executable_file[65536];
static uint8_t user_image[4096];

extern "C" bool hyper_run_user(const uint8_t*, uint64_t);

static uint16_t rd16(const uint8_t* p)
{
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

static uint32_t rd32(const uint8_t* p)
{
    return uint32_t(p[0]) |
           (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}

static uint64_t rd64(const uint8_t* p)
{
    return uint64_t(rd32(p)) |
           (uint64_t(rd32(p + 4)) << 32);
}

static uint32_t crc32c(const uint8_t* data, uint64_t size)
{
    uint32_t crc = 0xFFFFFFFFu;

    for (uint64_t i = 0; i < size; ++i) {
        crc ^= data[i];

        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^
                (0x82F63B78u & (0u - (crc & 1u)));
    }

    return ~crc;
}

static void zero_bytes(uint8_t* p, uint64_t n)
{
    for (uint64_t i = 0; i < n; ++i)
        p[i] = 0;
}

static void copy_bytes(uint8_t* dst, const uint8_t* src, uint64_t n)
{
    for (uint64_t i = 0; i < n; ++i)
        dst[i] = src[i];
}

static bool load_elf64(const uint8_t* elf,
                       uint64_t size,
                       uint64_t* entry_offset)
{
    constexpr uint64_t USER_BASE = 0x40000000;

    if (!elf || size < 64)
        return false;

    if (elf[0] != 0x7F || elf[1] != 'E' ||
        elf[2] != 'L' || elf[3] != 'F' ||
        elf[4] != 2 || elf[5] != 1 || elf[6] != 1)
        return false;

    if (rd16(elf + 16) != 2 || rd16(elf + 18) != 62)
        return false;

    const uint64_t entry = rd64(elf + 24);
    const uint64_t phoff = rd64(elf + 32);
    const uint16_t ehsize = rd16(elf + 52);
    const uint16_t phentsize = rd16(elf + 54);
    const uint16_t phnum = rd16(elf + 56);

    if (ehsize < 64 || phentsize < 56 || phnum == 0)
        return false;

    if (phoff > size ||
        uint64_t(phnum) > (size - phoff) / phentsize)
        return false;

    zero_bytes(user_image, sizeof(user_image));

    bool loaded = false;
    bool entry_executable = false;

    for (uint16_t i = 0; i < phnum; ++i) {
        const uint8_t* ph = elf + phoff + uint64_t(i) * phentsize;
        const uint32_t type = rd32(ph);

        // Reject dynamic linking and external interpreters.
        if (type == 2 || type == 3)
            return false;

        if (type != 1)
            continue;

        const uint32_t flags = rd32(ph + 4);
        const uint64_t offset = rd64(ph + 8);
        const uint64_t vaddr = rd64(ph + 16);
        const uint64_t filesz = rd64(ph + 32);
        const uint64_t memsz = rd64(ph + 40);

        if (memsz == 0 || filesz > memsz ||
            offset > size || filesz > size - offset)
            return false;

        if (vaddr < USER_BASE ||
            vaddr - USER_BASE > sizeof(user_image) ||
            memsz > sizeof(user_image) - (vaddr - USER_BASE))
            return false;

        copy_bytes(user_image + (vaddr - USER_BASE),
                   elf + offset, filesz);

        loaded = true;

        if ((flags & 1) &&
            entry >= vaddr &&
            entry - vaddr < memsz)
            entry_executable = true;
    }

    if (!loaded || !entry_executable || entry < USER_BASE ||
        entry - USER_BASE >= sizeof(user_image))
        return false;

    *entry_offset = entry - USER_BASE;
    return true;
}

static bool validate_a2ex(uint64_t file_size,
                          const uint8_t** payload,
                          uint64_t* payload_size)
{
    if (file_size < 64)
        return false;

    const uint8_t* h = executable_file;

    if (h[0] != 'A' || h[1] != '2' ||
        h[2] != 'E' || h[3] != 'X')
        return false;

    if (rd16(h + 4) != 1 || rd16(h + 6) > 0 ||
        rd32(h + 8) != 64 ||
        rd16(h + 12) != 2 ||
        rd16(h + 14) != 1 ||
        rd32(h + 16) != 0 ||
        rd64(h + 20) != 64)
        return false;

    const uint64_t length = rd64(h + 28);

    if (length == 0 || length != file_size - 64)
        return false;

    uint8_t header_copy[64];
    copy_bytes(header_copy, h, 64);

    const uint32_t expected_header_crc = rd32(h + 40);
    header_copy[40] = 0;
    header_copy[41] = 0;
    header_copy[42] = 0;
    header_copy[43] = 0;

    if (crc32c(header_copy, 64) != expected_header_crc)
        return false;

    if (crc32c(h + 64, length) != rd32(h + 36))
        return false;

    *payload = h + 64;
    *payload_size = length;
    return true;
}

extern "C" bool hyper_execute_a2ex(const char* path)
{
    if (!ATL2S::A2FS::is_mounted()) {
        console_write("A2EX: A2FS is not mounted.\n");
        return false;
    }

    if (!path || !*path) {
        console_write("Usage: ./program.a2ex\n");
        return false;
    }

    uint64_t file_size = 0;

    auto status = ATL2S::A2FS::read(
        path, executable_file, sizeof(executable_file), &file_size
    );

    if (status != ATL2S::A2FS::Status::OK) {
        console_write("A2EX: Cannot read executable: ");
        console_write(ATL2S::A2FS::status_string(status));
        console_put('\n');
        return false;
    }

    const uint8_t* payload = nullptr;
    uint64_t payload_size = 0;

    if (!validate_a2ex(file_size, &payload, &payload_size)) {
        console_write("A2EX: Invalid header or checksum.\n");
        return false;
    }

    uint64_t entry_offset = 0;

    if (!load_elf64(payload, payload_size, &entry_offset)) {
        console_write("A2EX: Unsupported or invalid ELF64 executable.\n");
        return false;
    }

    console_write("[A2EX] Loaded executable. Entering Ring 3.\n");

    if (!hyper_run_user(user_image, entry_offset)) {
        console_write("[A2EX] Could not enter userspace.\n");
        return false;
    }

    console_write("Program exited.\n");
    return true;
}
