#include "a2fs/ondisk.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

static uint64_t now_ns() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count());
}
static bool write_at(std::fstream& f, uint64_t offset, const void* p, size_t n) {
    f.seekp(static_cast<std::streamoff>(offset)); f.write(static_cast<const char*>(p), static_cast<std::streamsize>(n));
    return static_cast<bool>(f);
}
int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::cerr << "Usage: a2fs-mkfs <image-file> <size-MiB> [label]\n"; return 2;
    }
    char* end = nullptr; unsigned long long mib = std::strtoull(argv[2], &end, 10);
    if (!end || *end || mib < 1 || mib > 1048576ULL) { std::cerr << "Size must be 1..1048576 MiB.\n"; return 2; }
    const uint64_t total_bytes = mib * 1024ULL * 1024ULL;
    const uint64_t total_blocks = total_bytes / a2fs::kBlockSize;
    const uint64_t bitmap_blocks = (total_blocks + (a2fs::kBlockSize * 8ULL) - 1) / (a2fs::kBlockSize * 8ULL);
    const uint64_t inode_blocks = (a2fs::kDefaultInodeCount * a2fs::kInodeSize) / a2fs::kBlockSize;
    const uint64_t inode_start = a2fs::kFirstBitmapBlock + bitmap_blocks;
    const uint64_t data_start = inode_start + inode_blocks;
    const uint64_t backup = total_blocks - 1;
    if (data_start + 1 >= backup) { std::cerr << "Volume is too small for A2FS metadata.\n"; return 2; }

    std::fstream image(argv[1], std::ios::binary | std::ios::out | std::ios::trunc);
    if (!image) { std::cerr << "Cannot create image.\n"; return 1; }
    image.seekp(static_cast<std::streamoff>(total_bytes - 1)); image.put('\0');
    if (!image) { std::cerr << "Could not size image.\n"; return 1; }

    a2fs::Superblock sb{};
    sb.magic = a2fs::kSuperblockMagic; sb.major_version = a2fs::kMajorVersion; sb.minor_version = a2fs::kMinorVersion;
    sb.header_size = a2fs::kSuperblockHeaderSize; sb.block_size = a2fs::kBlockSize;
    sb.total_blocks = total_blocks; sb.free_blocks = backup - data_start; sb.root_inode = 1;
    sb.inode_count = a2fs::kDefaultInodeCount; sb.bitmap_start = a2fs::kFirstBitmapBlock; sb.bitmap_blocks = bitmap_blocks;
    sb.inode_table_start = inode_start; sb.inode_table_blocks = inode_blocks;
    sb.data_start = data_start; sb.data_blocks = backup - data_start; sb.backup_superblock = backup;
    sb.created_ns = sb.last_mount_ns = sb.last_modified_ns = now_ns();
    sb.feature_flags = a2fs::FeatureUtf8Names | a2fs::FeatureExtents | a2fs::FeatureCrc32c;
    sb.volume_state = a2fs::StateClean;
    std::random_device rd; for (auto& b : sb.volume_uuid) b = static_cast<uint8_t>(rd());
    sb.checksum = 0; sb.checksum = a2fs::crc32c(&sb, sizeof(sb));

    std::vector<uint8_t> bitmap(static_cast<size_t>(bitmap_blocks * a2fs::kBlockSize), 0);
    auto mark = [&bitmap](uint64_t block) { bitmap[static_cast<size_t>(block / 8)] |= static_cast<uint8_t>(1u << (block % 8)); };
    for (uint64_t b = 0; b < data_start; ++b) mark(b);
    mark(backup);
    for (uint64_t b = total_blocks; b < bitmap_blocks * a2fs::kBlockSize * 8ULL; ++b) mark(b);

    a2fs::Inode root{}; root.inode_number = 1; root.generation = 1; root.object_type = a2fs::TypeDirectory;
    root.mode = 0755; root.link_count = 2; root.creation_time_ns = root.change_time_ns = root.modification_time_ns = now_ns();
    root.parent_inode = 1;

    std::vector<uint8_t> zero_block(a2fs::kBlockSize, 0);
    image.close(); image.open(argv[1], std::ios::binary | std::ios::in | std::ios::out);
    if (!image) { std::cerr << "Cannot reopen image.\n"; return 1; }
    if (!write_at(image, a2fs::kBlockSize, &sb, sizeof(sb)) ||
        !write_at(image, sb.bitmap_start * a2fs::kBlockSize, bitmap.data(), bitmap.size()) ||
        !write_at(image, sb.inode_table_start * a2fs::kBlockSize, &root, sizeof(root)) ||
        !write_at(image, sb.backup_superblock * a2fs::kBlockSize, &sb, sizeof(sb))) {
        std::cerr << "Failed writing filesystem metadata.\n"; return 1;
    }
    image.flush(); if (!image) { std::cerr << "Image flush failed.\n"; return 1; }
    std::cout << "A2FS 1.0 image created: " << argv[1] << "\n"
              << "Size: " << mib << " MiB; blocks: " << total_blocks << "\n"
              << "Bitmap: block " << sb.bitmap_start << " (" << sb.bitmap_blocks << " blocks)\n"
              << "Inode table: block " << sb.inode_table_start << " (" << sb.inode_table_blocks << " blocks)\n"
              << "Data: block " << sb.data_start << " (" << sb.data_blocks << " blocks)\n"
              << "Backup superblock: block " << sb.backup_superblock << "\n"
              << "Note: freshly formatted, empty root directory; no journaling in 1.0.\n";
    return 0;
}
