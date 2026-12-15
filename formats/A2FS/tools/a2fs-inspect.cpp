#include "a2fs/ondisk.hpp"
#include <fstream>
#include <iostream>
#include <iomanip>
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "Usage: a2fs-inspect <image-file>\n"; return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::cerr << "Cannot open image.\n"; return 1; }
    a2fs::Superblock sb{}; f.seekg(a2fs::kBlockSize); f.read(reinterpret_cast<char*>(&sb), sizeof(sb));
    if (!f || !a2fs::validate_superblock(&sb, sizeof(sb))) { std::cerr << "Invalid A2FS primary superblock or checksum.\n"; return 1; }
    std::cout << "A2FS " << sb.major_version << '.' << sb.minor_version << "\n"
              << "Block size: " << sb.block_size << "\nTotal blocks: " << sb.total_blocks
              << "\nFree blocks (recorded): " << sb.free_blocks
              << "\nRoot inode: " << sb.root_inode << "\nInodes: " << sb.inode_count
              << "\nBitmap: " << sb.bitmap_start << " + " << sb.bitmap_blocks << " blocks"
              << "\nInode table: " << sb.inode_table_start << " + " << sb.inode_table_blocks << " blocks"
              << "\nData: " << sb.data_start << " + " << sb.data_blocks << " blocks"
              << "\nBackup superblock: " << sb.backup_superblock
              << "\nVolume state: " << sb.volume_state << "\nJournaling: absent in format 1.0\n";
    return 0;
}
