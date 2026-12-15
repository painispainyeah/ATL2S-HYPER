
#ifndef ATL2S_BLOCK_DEVICE_HPP
#define ATL2S_BLOCK_DEVICE_HPP

#include <stdint.h>

namespace ATL2S {
namespace Storage {

enum class BlockStatus : uint8_t {
    OK = 0,
    INVALID_ARGUMENT,
    OUT_OF_RANGE,
    READ_ONLY,
    DEVICE_ERROR,
    NOT_INITIALIZED,
    UNSUPPORTED
};

struct BlockDevice;

struct BlockDeviceOps {
    BlockStatus (*read)(
        BlockDevice* device,
        uint64_t lba,
        uint32_t count,
        void* buffer
    );

    BlockStatus (*write)(
        BlockDevice* device,
        uint64_t lba,
        uint32_t count,
        const void* buffer
    );

    BlockStatus (*flush)(
        BlockDevice* device
    );
};

struct BlockDevice {
    const char* name;

    uint64_t sector_count;
    uint32_t sector_size;

    bool initialized;
    bool read_only;

    void* driver_data;
    const BlockDeviceOps* operations;
};

BlockStatus initialize_device(
    BlockDevice* device,
    const char* name,
    uint64_t sector_count,
    uint32_t sector_size,
    bool read_only,
    void* driver_data,
    const BlockDeviceOps* operations
);

BlockStatus read_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    void* buffer
);

BlockStatus write_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    const void* buffer
);

BlockStatus flush_device(
    BlockDevice* device
);

uint64_t get_device_capacity_bytes(
    const BlockDevice* device
);

}
}

#endif
