
#include "ata_pio.hpp"

extern "C" void initialize_storage() {
    using namespace ATL2S::Storage;

    // Detect and initialize the primary IDE master.
    AtaStatus status = ata_pio_initialize();

    // The disk can now be retrieved with:
    //
    // BlockDevice* disk = ata_pio_get_block_device();
    //
    // Partition discovery and filesystem mounting
    // will be initialized in later stages.

    (void)status;
}
