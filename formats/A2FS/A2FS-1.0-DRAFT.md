# A2FS 1.0 Draft 1 — On-disk format

Status: implementation draft. This document and `include/a2fs/ondisk.hpp` define the prototype format shipped with ATL2S SQUARE and HYPER 0.2.0-dev.

## Design decisions

- 4096-byte blocks; all on-disk integers little-endian.
- 64-bit physical block addresses.
- Hybrid extent allocation: two inline extents per inode, then an external extent tree.
- No journaling in 1.0. Journaling remains a possible later feature, not a permanently forbidden one.
- CRC32C protects metadata structures.
- UTF-8, case-preserving names; 255-byte maximum filename.
- FAT interoperability is provided by 8.3 aliases and separate FAT32 driver/import-export support. A2FS is not FAT32 and does not embed a FAT allocation table.

## Volume layout

All locations are absolute block numbers from the beginning of the volume.

| Region | Location |
|---|---|
| Reserved boot area | block 0 |
| Primary superblock | block 1 |
| Allocation bitmap | begins at block 2 |
| Inode table | immediately after bitmap |
| Data region | immediately after inode table |
| Backup superblock | final block of volume |

The prototype formatter uses 1024 inodes (128 bytes each, 32 blocks). Bitmap length is `ceil(total_blocks / 32768)` blocks. Bits are numbered least-significant-bit first within each byte; 1 means allocated, 0 means free. Blocks before `data_start` and the final backup-superblock block are marked allocated. Unused tail bits in the bitmap are marked allocated.

## Superblock

The primary superblock is stored at byte offset 4096. Its defined structure is 256 bytes; the rest of the 4096-byte block is zero. The backup copy is stored at `backup_superblock * 4096`. The checksum is CRC32C over the 256-byte structure with the checksum field set to zero. See `Superblock` in the header for exact field offsets and widths.

Magic bytes are `A2FS`. Version 1.0 uses feature bits: bit 0 UTF-8 names, bit 1 extents, bit 2 CRC32C. Unknown incompatible features must prevent read-write mounting.

## Inodes

The inode table contains 128-byte records. Inode numbers are 1-based; inode N occupies slot N-1. A zero object type marks a free inode. The root directory is inode 1. The inode has two 16-byte inline extents; if more extents are needed, `extent_tree_root` references an external extent tree. Logical block numbers are 32-bit, giving a maximum logical file size of 2^32 * 4096 = 16 TiB.

Object type values are defined in `ObjectType`. Timestamps are signed nanoseconds since the Unix epoch. Permissions use Unix mode bits. `allocated_bytes` counts allocated data bytes, excluding metadata.

## Extents and extent trees

An extent is `{ uint32 logical_start, uint64 physical_start, uint32 block_count }`. It maps `block_count` consecutive logical blocks to consecutive physical blocks. Extents must be nonempty, non-overlapping in logical space, and entirely within the data region.

An extent-tree node occupies one block. Its 32-byte header is `ExtentTreeHeader`; the remaining bytes hold 16-byte entries. Level 0 nodes contain extents; higher levels contain child references encoded by the implementation-defined internal-entry variant, to be frozen before read-write driver release. The node magic bytes are `A2ET` (not `A2EX`, which is reserved for the executable format).

## Directories

Directory contents are a sequence of variable-length records in directory data blocks. Each record starts with the 28-byte `DirectoryEntryHeader`, followed by `name_length` UTF-8 bytes. `record_length` includes the header and name and is aligned to 8 bytes. A record may not cross a 4096-byte block boundary. Inode number zero denotes an unused record. `short_name` is an optional space-padded 8.3 alias; it is not the canonical filename.

## Allocation and crash behavior

A2FS 1.0 has no journal. The volume state values are Clean=0, Dirty=1, RecoveryRequired=2, ReadOnly=3. A writable mount marks the volume dirty; clean unmount flushes metadata and marks it clean. This is not a guarantee of transactional crash safety. A2FSCK is required to detect orphaned inodes, invalid extents, bitmap disagreement, malformed directory records, and primary/backup superblock disagreement.

CRC32C is implemented for the primary and backup superblocks in this prototype. CRC placement for inode-table blocks, directory blocks, extent-tree nodes, and bitmap blocks is reserved for finalization before the first read-write driver. The current formatter does not claim checksums for those structures yet.

## Compatibility

A2FS volumes are native. FAT32 volumes are mounted through a separate FAT32 filesystem driver behind the ATL2S VFS. Import/export utilities and 8.3 aliases provide interoperability. The current prototype does not yet include a FAT32 driver or A2FS kernel block-device mount implementation.

## Reserved / not yet frozen

Extent-tree internal-node entry encoding, metadata-block checksum trailers, Unicode normalization policy, inode reuse/generation rules, symlink payload encoding, and full crash-safe metadata update ordering remain open items. Do not treat this draft as a stable external interchange standard yet.
