
#include "ata_pio.hpp"

namespace ATL2S {
namespace Storage {

namespace {

constexpr uint16_t ATA_PRIMARY_IO = 0x1F0;
constexpr uint16_t ATA_PRIMARY_CONTROL = 0x3F6;

constexpr uint8_t ATA_REG_DATA = 0;
constexpr uint8_t ATA_REG_ERROR = 1;
constexpr uint8_t ATA_REG_SECTOR_COUNT = 2;
constexpr uint8_t ATA_REG_LBA_LOW = 3;
constexpr uint8_t ATA_REG_LBA_MID = 4;
constexpr uint8_t ATA_REG_LBA_HIGH = 5;
constexpr uint8_t ATA_REG_DEVICE = 6;
constexpr uint8_t ATA_REG_STATUS = 7;
constexpr uint8_t ATA_REG_COMMAND = 7;

constexpr uint8_t ATA_CMD_IDENTIFY = 0xEC;
constexpr uint8_t ATA_CMD_READ = 0x20;
constexpr uint8_t ATA_CMD_WRITE = 0x30;
constexpr uint8_t ATA_CMD_FLUSH = 0xE7;

constexpr uint8_t ATA_STATUS_ERR = 0x01;
constexpr uint8_t ATA_STATUS_DRQ = 0x08;
constexpr uint8_t ATA_STATUS_DF = 0x20;
constexpr uint8_t ATA_STATUS_BSY = 0x80;

constexpr uint32_t ATA_TIMEOUT = 1000000;
constexpr uint64_t ATA_LBA28_LIMIT = 0x10000000ULL;

static AtaDeviceInfo g_info = {};
static BlockDevice g_block_device = {};
static bool g_initialized = false;

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile(
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;

    asm volatile(
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

static inline void insw(uint16_t port, void* buffer, uint32_t count) {
    asm volatile(
        "cld; rep insw"
        : "+D"(buffer), "+c"(count)
        : "d"(port)
        : "memory"
    );
}

static inline void outsw(
    uint16_t port,
    const void* buffer,
    uint32_t count
) {
    asm volatile(
        "cld; rep outsw"
        : "+S"(buffer), "+c"(count)
        : "d"(port)
        : "memory"
    );
}

static void io_delay() {
    inb(ATA_PRIMARY_CONTROL);
    inb(ATA_PRIMARY_CONTROL);
    inb(ATA_PRIMARY_CONTROL);
    inb(ATA_PRIMARY_CONTROL);
}

static uint8_t read_register(uint8_t reg) {
    return inb(ATA_PRIMARY_IO + reg);
}

static void write_register(uint8_t reg, uint8_t value) {
    outb(ATA_PRIMARY_IO + reg, value);
}

static bool wait_not_busy() {
    for (uint32_t i = 0; i < ATA_TIMEOUT; ++i) {
        uint8_t status = read_register(ATA_REG_STATUS);

        if (status == 0xFF || status == 0x00) {
            return false;
        }

        if (!(status & ATA_STATUS_BSY)) {
            return true;
        }
    }

    return false;
}

static bool wait_data_request() {
    for (uint32_t i = 0; i < ATA_TIMEOUT; ++i) {
        uint8_t status = read_register(ATA_REG_STATUS);

        if (status == 0xFF || status == 0x00) {
            return false;
        }

        if (status & ATA_STATUS_ERR) {
            return false;
        }

        if (status & ATA_STATUS_DF) {
            return false;
        }

        if (!(status & ATA_STATUS_BSY) &&
            (status & ATA_STATUS_DRQ)) {
            return true;
        }
    }

    return false;
}

static bool select_drive(uint8_t value) {
    write_register(ATA_REG_DEVICE, value);
    io_delay();

    return wait_not_busy();
}

static bool identify_device(uint16_t* identify_buffer) {
    if (!select_drive(0xA0)) {
        return false;
    }

    write_register(ATA_REG_SECTOR_COUNT, 0);
    write_register(ATA_REG_LBA_LOW, 0);
    write_register(ATA_REG_LBA_MID, 0);
    write_register(ATA_REG_LBA_HIGH, 0);

    write_register(ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    io_delay();

    uint8_t status = read_register(ATA_REG_STATUS);

    if (status == 0x00 || status == 0xFF) {
        return false;
    }

    if (!wait_not_busy()) {
        return false;
    }

    status = read_register(ATA_REG_STATUS);

    if (status & ATA_STATUS_ERR) {
        return false;
    }

    if (read_register(ATA_REG_LBA_MID) != 0 ||
        read_register(ATA_REG_LBA_HIGH) != 0) {
        return false;
    }

    if (!wait_data_request()) {
        return false;
    }

    insw(ATA_PRIMARY_IO + ATA_REG_DATA, identify_buffer, 256);

    return true;
}

static void extract_model(
    const uint16_t* identify_buffer,
    char* output
) {
    for (uint32_t i = 0; i < 20; ++i) {
        uint16_t word = identify_buffer[27 + i];

        output[i * 2] = static_cast<char>(word >> 8);
        output[i * 2 + 1] = static_cast<char>(word & 0xFF);
    }

    output[40] = '\0';

    for (int i = 39; i >= 0; --i) {
        if (output[i] == ' ' || output[i] == '\0') {
            output[i] = '\0';
        } else {
            break;
        }
    }
}

static BlockStatus ata_read_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    void* buffer
) {
    if (!device || !buffer || count == 0) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (!g_initialized || !g_info.present) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (lba >= g_info.sector_count ||
        count > g_info.sector_count - lba) {
        return BlockStatus::OUT_OF_RANGE;
    }

    if (lba + count > ATA_LBA28_LIMIT) {
        return BlockStatus::UNSUPPORTED;
    }

    uint16_t* destination = static_cast<uint16_t*>(buffer);

    for (uint32_t sector = 0; sector < count; ++sector) {
        if (!select_drive(
            static_cast<uint8_t>(
                0xE0 | ((lba + sector) >> 24)
            )
        )) {
            return BlockStatus::DEVICE_ERROR;
        }

        write_register(ATA_REG_SECTOR_COUNT, 1);
        write_register(ATA_REG_LBA_LOW,
            static_cast<uint8_t>(lba + sector));
        write_register(ATA_REG_LBA_MID,
            static_cast<uint8_t>((lba + sector) >> 8));
        write_register(ATA_REG_LBA_HIGH,
            static_cast<uint8_t>((lba + sector) >> 16));

        write_register(ATA_REG_COMMAND, ATA_CMD_READ);

        if (!wait_data_request()) {
            return BlockStatus::DEVICE_ERROR;
        }

        insw(
            ATA_PRIMARY_IO + ATA_REG_DATA,
            destination,
            256
        );

        destination += 256;
    }

    return BlockStatus::OK;
}

static BlockStatus ata_write_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    const void* buffer
) {
    if (!device || !buffer || count == 0) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (!g_initialized || !g_info.present) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (device->read_only) {
        return BlockStatus::READ_ONLY;
    }

    if (lba >= g_info.sector_count ||
        count > g_info.sector_count - lba) {
        return BlockStatus::OUT_OF_RANGE;
    }

    if (lba + count > ATA_LBA28_LIMIT) {
        return BlockStatus::UNSUPPORTED;
    }

    const uint16_t* source =
        static_cast<const uint16_t*>(buffer);

    for (uint32_t sector = 0; sector < count; ++sector) {
        if (!select_drive(
            static_cast<uint8_t>(
                0xE0 | ((lba + sector) >> 24)
            )
        )) {
            return BlockStatus::DEVICE_ERROR;
        }

        write_register(ATA_REG_SECTOR_COUNT, 1);
        write_register(ATA_REG_LBA_LOW,
            static_cast<uint8_t>(lba + sector));
        write_register(ATA_REG_LBA_MID,
            static_cast<uint8_t>((lba + sector) >> 8));
        write_register(ATA_REG_LBA_HIGH,
            static_cast<uint8_t>((lba + sector) >> 16));

        write_register(ATA_REG_COMMAND, ATA_CMD_WRITE);

        if (!wait_data_request()) {
            return BlockStatus::DEVICE_ERROR;
        }

        outsw(
            ATA_PRIMARY_IO + ATA_REG_DATA,
            source,
            256
        );

        source += 256;

        if (!wait_not_busy()) {
            return BlockStatus::DEVICE_ERROR;
        }
    }

    return BlockStatus::OK;
}

static BlockStatus ata_flush(BlockDevice* device) {
    if (!device || !g_initialized) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (!select_drive(0xE0)) {
        return BlockStatus::DEVICE_ERROR;
    }

    write_register(ATA_REG_COMMAND, ATA_CMD_FLUSH);

    if (!wait_not_busy()) {
        return BlockStatus::DEVICE_ERROR;
    }

    uint8_t status = read_register(ATA_REG_STATUS);

    if (status & (ATA_STATUS_ERR | ATA_STATUS_DF)) {
        return BlockStatus::DEVICE_ERROR;
    }

    return BlockStatus::OK;
}

static const BlockDeviceOps g_operations = {
    ata_read_blocks,
    ata_write_blocks,
    ata_flush
};

}

AtaStatus ata_pio_initialize() {
    uint16_t identify_buffer[256] = {};

    g_initialized = false;
    g_info = {};
    g_block_device = {};

    if (!identify_device(identify_buffer)) {
        return AtaStatus::NO_DEVICE;
    }

    if (!(identify_buffer[49] & (1 << 9))) {
        return AtaStatus::UNSUPPORTED;
    }

    uint64_t sectors =
        static_cast<uint64_t>(identify_buffer[60]) |
        (static_cast<uint64_t>(identify_buffer[61]) << 16);

    if (sectors == 0) {
        return AtaStatus::IDENTIFY_FAILED;
    }

    if (sectors > ATA_LBA28_LIMIT) {
        sectors = ATA_LBA28_LIMIT;
    }

    g_info.present = true;
    g_info.supports_lba = true;
    g_info.sector_count = sectors;
    g_info.sector_size = 512;

    extract_model(identify_buffer, g_info.model);

    g_block_device.name = "ata0";
    g_block_device.sector_count = sectors;
    g_block_device.sector_size = 512;
    g_block_device.initialized = true;
    g_block_device.read_only = false;
    g_block_device.driver_data = nullptr;
    g_block_device.operations = &g_operations;

    g_initialized = true;

    return AtaStatus::OK;
}

const AtaDeviceInfo* ata_pio_get_info() {
    if (!g_initialized) {
        return nullptr;
    }

    return &g_info;
}

BlockDevice* ata_pio_get_block_device() {
    if (!g_initialized) {
        return nullptr;
    }

    return &g_block_device;
}

}
}
