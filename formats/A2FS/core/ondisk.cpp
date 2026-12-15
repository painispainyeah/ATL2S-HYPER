#include "a2fs/ondisk.hpp"

namespace a2fs {
uint32_t crc32c(const void* data, size_t length, uint32_t seed) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint32_t crc = ~seed;
    for (size_t i = 0; i < length; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0x82F63B78u & (0u - (crc & 1u)));
    }
    return ~crc;
}

bool validate_superblock(const Superblock* sb, size_t available_bytes) {
    if (!sb || available_bytes < sizeof(Superblock)) return false;
    if (sb->magic != kSuperblockMagic || sb->major_version != kMajorVersion) return false;
    if (sb->header_size != kSuperblockHeaderSize || sb->block_size != kBlockSize) return false;
    if (sb->total_blocks < 16 || sb->backup_superblock >= sb->total_blocks) return false;
    if (sb->root_inode == 0 || sb->inode_count == 0) return false;
    if (sb->bitmap_start >= sb->total_blocks || sb->bitmap_blocks == 0) return false;
    if (sb->inode_table_start >= sb->total_blocks || sb->inode_table_blocks == 0) return false;
    if (sb->data_start >= sb->total_blocks || sb->data_blocks == 0) return false;
    if (sb->data_start + sb->data_blocks > sb->backup_superblock) return false;
    Superblock copy = *sb;
    const uint32_t expected = copy.checksum;
    copy.checksum = 0;
    return crc32c(&copy, sizeof(copy)) == expected;
}
}
