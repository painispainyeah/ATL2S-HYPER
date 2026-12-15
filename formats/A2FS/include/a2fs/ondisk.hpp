#pragma once
#include <stdint.h>
#include <stddef.h>

namespace a2fs {
static constexpr uint32_t kBlockSize = 4096;
static constexpr uint16_t kMajorVersion = 1;
static constexpr uint16_t kMinorVersion = 0;
static constexpr uint32_t kSuperblockMagic = 0x53463241u; // bytes: A2FS
static constexpr uint32_t kExtentNodeMagic = 0x54453241u; // bytes: A2ET
static constexpr uint32_t kBootAreaBlock = 0;
static constexpr uint32_t kPrimarySuperblockBlock = 1;
static constexpr uint32_t kFirstBitmapBlock = 2;
static constexpr uint32_t kDefaultInodeCount = 1024;
static constexpr uint32_t kInodeSize = 128;
static constexpr uint32_t kSuperblockHeaderSize = 256;
static constexpr uint32_t kSuperblockChecksumOffset = 152;

enum ObjectType : uint8_t {
    TypeFree = 0, TypeRegular = 1, TypeDirectory = 2, TypeSymlink = 3,
    TypeCharacterDevice = 4, TypeBlockDevice = 5, TypeFifo = 6, TypeSocket = 7
};
enum VolumeState : uint32_t { StateClean = 0, StateDirty = 1, StateRecoveryRequired = 2, StateReadOnly = 3 };
enum FeatureFlags : uint32_t { FeatureNone = 0, FeatureUtf8Names = 1u << 0, FeatureExtents = 1u << 1, FeatureCrc32c = 1u << 2 };

#pragma pack(push, 1)
struct Superblock {
    uint32_t magic;
    uint16_t major_version;
    uint16_t minor_version;
    uint32_t header_size;
    uint32_t block_size;
    uint64_t total_blocks;
    uint64_t free_blocks;
    uint64_t root_inode;
    uint64_t inode_count;
    uint64_t bitmap_start;
    uint64_t bitmap_blocks;
    uint64_t inode_table_start;
    uint64_t inode_table_blocks;
    uint64_t data_start;
    uint64_t data_blocks;
    uint64_t backup_superblock;
    uint8_t volume_uuid[16];
    uint64_t created_ns;
    uint64_t last_mount_ns;
    uint64_t last_modified_ns;
    uint32_t feature_flags;
    uint32_t volume_state;
    uint32_t checksum;
    uint8_t reserved[100];
};

struct Extent {
    uint32_t logical_start;
    uint64_t physical_start;
    uint32_t block_count;
};

struct Inode {
    uint64_t inode_number;
    uint32_t generation;
    uint8_t object_type;
    uint8_t flags;
    uint16_t mode;
    uint32_t owner_uid;
    uint32_t owner_gid;
    uint32_t link_count;
    uint32_t extent_count;
    uint64_t file_size;
    uint64_t allocated_bytes;
    int64_t access_time_ns;
    int64_t modification_time_ns;
    int64_t change_time_ns;
    int64_t creation_time_ns;
    uint64_t parent_inode;
    uint64_t extent_tree_root;
    Extent inline_extents[2];
};

struct ExtentTreeHeader {
    uint32_t magic;
    uint16_t level;
    uint16_t entry_count;
    uint64_t generation;
    uint64_t parent_block;
    uint32_t checksum;
    uint32_t reserved;
};

struct DirectoryEntryHeader {
    uint64_t inode_number;
    uint16_t record_length;
    uint16_t name_length;
    uint8_t object_type;
    uint8_t flags;
    char short_name[11];
    uint8_t reserved[3];
};
#pragma pack(pop)

static_assert(sizeof(Superblock) == 256, "A2FS superblock must be 256 bytes");
static_assert(sizeof(Extent) == 16, "A2FS extent must be 16 bytes");
static_assert(sizeof(Inode) == 128, "A2FS inode must be 128 bytes");
static_assert(sizeof(ExtentTreeHeader) == 32, "A2FS extent-tree header must be 32 bytes");
static_assert(sizeof(DirectoryEntryHeader) == 28, "A2FS directory header must be 28 bytes");

uint32_t crc32c(const void* data, size_t length, uint32_t seed = 0);
bool validate_superblock(const Superblock* sb, size_t available_bytes);
}
