
#include "block_device.hpp"

namespace ATL2S {
namespace Storage {

BlockStatus initialize_device(
    BlockDevice* device,
    const char* name,
    uint64_t sector_count,
    uint32_t sector_size,
    bool read_only,
    void* driver_data,
    const BlockDeviceOps* operations
) {
    if (!device || !operations || !operations->read) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (sector_count == 0 || sector_size == 0) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (sector_size > 65536) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    device->name = name;
    device->sector_count = sector_count;
    device->sector_size = sector_size;

    device->initialized = true;
    device->read_only = read_only;

    device->driver_data = driver_data;
    device->operations = operations;

    return BlockStatus::OK;
}

BlockStatus read_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    void* buffer
) {
    if (!device || !buffer || count == 0) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (!device->initialized || !device->operations) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (!device->operations->read) {
        return BlockStatus::UNSUPPORTED;
    }

    if (lba >= device->sector_count ||
        static_cast<uint64_t>(count) > device->sector_count - lba) {
        return BlockStatus::OUT_OF_RANGE;
    }

    return device->operations->read(
        device, lba, count, buffer
    );
}

BlockStatus write_blocks(
    BlockDevice* device,
    uint64_t lba,
    uint32_t count,
    const void* buffer
) {
    if (!device || !buffer || count == 0) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (!device->initialized || !device->operations) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (device->read_only) {
        return BlockStatus::READ_ONLY;
    }

    if (!device->operations->write) {
        return BlockStatus::UNSUPPORTED;
    }

    if (lba >= device->sector_count ||
        static_cast<uint64_t>(count) > device->sector_count - lba) {
        return BlockStatus::OUT_OF_RANGE;
    }

    return device->operations->write(
        device, lba, count, buffer
    );
}

BlockStatus flush_device(BlockDevice* device) {
    if (!device) {
        return BlockStatus::INVALID_ARGUMENT;
    }

    if (!device->initialized || !device->operations) {
        return BlockStatus::NOT_INITIALIZED;
    }

    if (!device->operations->flush) {
        return BlockStatus::UNSUPPORTED;
    }

    return device->operations->flush(device);
}

uint64_t get_device_capacity_bytes(
    const BlockDevice* device
) {
    if (!device || !device->initialized) {
        return 0;
    }

    if (device->sector_count >
        UINT64_MAX / device->sector_size) {
        return 0;
    }

    return device->sector_count * device->sector_size;
}

}
}
