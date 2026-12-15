
#ifndef ATL2S_ATA_PIO_HPP
#define ATL2S_ATA_PIO_HPP

#include <stdint.h>
#include "block_device.hpp"

namespace ATL2S {
namespace Storage {

enum class AtaStatus : uint8_t {
    OK,
    NO_DEVICE,
    IDENTIFY_FAILED,
    UNSUPPORTED,
    TIMEOUT,
    DEVICE_ERROR,
    INVALID_ARGUMENT
};

struct AtaDeviceInfo {
    bool present;
    bool supports_lba;
    uint64_t sector_count;
    uint32_t sector_size;
    char model[41];
};

AtaStatus ata_pio_initialize();

const AtaDeviceInfo* ata_pio_get_info();

BlockDevice* ata_pio_get_block_device();

}
}

#endif
