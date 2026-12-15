
#include "a2fs.hpp"
#include "block_device.hpp"
#include "../../../formats/A2FS/include/a2fs/ondisk.hpp"

#include <stdint.h>
#include <stddef.h>

namespace ATL2S {
namespace A2FS {

static constexpr uint32_t SECTOR_SIZE = 512;
static constexpr uint32_t SECTORS_PER_BLOCK = 8;
static constexpr uint32_t BLOCK_SIZE = 4096;
static constexpr uint32_t MAX_NAME_LENGTH = 255;
static constexpr uint32_t MAX_PATH_LENGTH = 255;

static Storage::BlockDevice* g_device = nullptr;
static a2fs::Superblock g_superblock{};

static bool g_mounted = false;
static uint64_t g_current_directory = 1;

static char g_current_path[MAX_PATH_LENGTH + 1] = "/";

static uint8_t g_block_buffer[BLOCK_SIZE];
static uint8_t g_bitmap_buffer[BLOCK_SIZE];

static uint64_t g_bitmap_cached_block = UINT64_MAX;
static bool g_bitmap_dirty = false;

/* =========================================================
   STRING HELPERS
   ========================================================= */

static uint32_t string_length(const char* s)
{
    if (!s)
        return 0;

    uint32_t n = 0;

    while (s[n])
        ++n;

    return n;
}

static bool string_equal(const char* a, const char* b)
{
    if (!a || !b)
        return false;

    while (*a && *b)
    {
        if (*a != *b)
            return false;

        ++a;
        ++b;
    }

    return *a == 0 && *b == 0;
}

static void string_copy(char* destination, const char* source)
{
    while (*source)
        *destination++ = *source++;

    *destination = 0;
}

static bool valid_name(const char* name)
{
    if (!name)
        return false;

    uint32_t length = string_length(name);

    if (!length || length > MAX_NAME_LENGTH)
        return false;

    if (string_equal(name, ".") || string_equal(name, ".."))
        return false;

    for (uint32_t i = 0; i < length; ++i)
    {
        if (name[i] == '/' || name[i] == '\\')
            return false;
    }

    return true;
}

/* =========================================================
   BLOCK DEVICE
   ========================================================= */

static bool read_block(uint64_t block, void* buffer)
{
    if (!g_device || !g_device->initialized || !buffer)
        return false;

    if (block >= g_superblock.total_blocks)
        return false;

    return Storage::read_blocks(
        g_device,
        block * SECTORS_PER_BLOCK,
        SECTORS_PER_BLOCK,
        buffer
    ) == Storage::BlockStatus::OK;
}

static bool write_block(uint64_t block, const void* buffer)
{
    if (!g_device || !g_device->initialized ||
        g_device->read_only || !buffer)
        return false;

    if (block >= g_superblock.total_blocks)
        return false;

    return Storage::write_blocks(
        g_device,
        block * SECTORS_PER_BLOCK,
        SECTORS_PER_BLOCK,
        buffer
    ) == Storage::BlockStatus::OK;
}

static bool flush_device()
{
    return g_device &&
        Storage::flush_device(g_device) == Storage::BlockStatus::OK;
}

static bool update_superblock()
{
    g_superblock.checksum = 0;

    g_superblock.checksum =
        a2fs::crc32c(&g_superblock, sizeof(g_superblock));

    uint8_t buffer[BLOCK_SIZE] = {};

    *reinterpret_cast<a2fs::Superblock*>(buffer) = g_superblock;

    if (!write_block(a2fs::kPrimarySuperblockBlock, buffer))
        return false;

    if (!write_block(g_superblock.backup_superblock, buffer))
        return false;

    return flush_device();
}

/* =========================================================
   INODES
   ========================================================= */

static uint64_t inode_offset(uint64_t number)
{
    return (number - 1) * sizeof(a2fs::Inode);
}

static bool read_inode(uint64_t number, a2fs::Inode* inode)
{
    if (!inode || number == 0 ||
        number > g_superblock.inode_count)
        return false;

    uint64_t offset = inode_offset(number);

    uint64_t block =
        g_superblock.inode_table_start + offset / BLOCK_SIZE;

    uint32_t within =
        static_cast<uint32_t>(offset % BLOCK_SIZE);

    if (within + sizeof(a2fs::Inode) > BLOCK_SIZE)
        return false;

    if (!read_block(block, g_block_buffer))
        return false;

    const a2fs::Inode* source =
        reinterpret_cast<const a2fs::Inode*>(
            g_block_buffer + within
        );

    *inode = *source;

    return true;
}

static bool write_inode(const a2fs::Inode* inode)
{
    if (!inode || inode->inode_number == 0 ||
        inode->inode_number > g_superblock.inode_count)
        return false;

    uint64_t offset = inode_offset(inode->inode_number);

    uint64_t block =
        g_superblock.inode_table_start + offset / BLOCK_SIZE;

    uint32_t within =
        static_cast<uint32_t>(offset % BLOCK_SIZE);

    if (within + sizeof(a2fs::Inode) > BLOCK_SIZE)
        return false;

    if (!read_block(block, g_block_buffer))
        return false;

    a2fs::Inode* destination =
        reinterpret_cast<a2fs::Inode*>(
            g_block_buffer + within
        );

    *destination = *inode;

    return write_block(block, g_block_buffer);
}

/* =========================================================
   BITMAP
   ========================================================= */

static bool load_bitmap_block(uint64_t index)
{
    if (index >= g_superblock.bitmap_blocks)
        return false;

    if (g_bitmap_cached_block == index)
        return true;

    if (g_bitmap_dirty)
    {
        if (!write_block(
            g_superblock.bitmap_start + g_bitmap_cached_block,
            g_bitmap_buffer))
            return false;

        g_bitmap_dirty = false;
    }

    if (!read_block(
        g_superblock.bitmap_start + index,
        g_bitmap_buffer))
        return false;

    g_bitmap_cached_block = index;

    return true;
}

static bool flush_bitmap()
{
    if (!g_bitmap_dirty)
        return true;

    if (!write_block(
        g_superblock.bitmap_start + g_bitmap_cached_block,
        g_bitmap_buffer))
        return false;

    g_bitmap_dirty = false;

    return true;
}

static bool bitmap_get(uint64_t block, bool* allocated)
{
    if (!allocated || block >= g_superblock.total_blocks)
        return false;

    uint64_t byte_index = block / 8;
    uint64_t bitmap_block = byte_index / BLOCK_SIZE;

    if (!load_bitmap_block(bitmap_block))
        return false;

    uint32_t byte_offset =
        static_cast<uint32_t>(byte_index % BLOCK_SIZE);

    uint8_t mask =
        static_cast<uint8_t>(1u << (block % 8));

    *allocated =
        (g_bitmap_buffer[byte_offset] & mask) != 0;

    return true;
}

static bool bitmap_set(uint64_t block, bool allocated)
{
    if (block >= g_superblock.total_blocks)
        return false;

    uint64_t byte_index = block / 8;
    uint64_t bitmap_block = byte_index / BLOCK_SIZE;

    if (!load_bitmap_block(bitmap_block))
        return false;

    uint32_t byte_offset =
        static_cast<uint32_t>(byte_index % BLOCK_SIZE);

    uint8_t mask =
        static_cast<uint8_t>(1u << (block % 8));

    if (allocated)
        g_bitmap_buffer[byte_offset] |= mask;
    else
        g_bitmap_buffer[byte_offset] &=
            static_cast<uint8_t>(~mask);

    g_bitmap_dirty = true;

    return true;
}

static bool allocate_run(uint32_t count, uint64_t* first_block)
{
    if (!count || !first_block)
        return false;

    if (count > g_superblock.free_blocks)
        return false;

    uint64_t run_start = 0;
    uint32_t run_length = 0;

    for (uint64_t block = g_superblock.data_start;
         block < g_superblock.backup_superblock;
         ++block)
    {
        bool allocated = false;

        if (!bitmap_get(block, &allocated))
            return false;

        if (!allocated)
        {
            if (!run_length)
                run_start = block;

            ++run_length;

            if (run_length == count)
            {
                for (uint32_t i = 0; i < count; ++i)
                {
                    if (!bitmap_set(run_start + i, true))
                        return false;
                }

                if (!flush_bitmap())
                    return false;

                g_superblock.free_blocks -= count;

                if (!update_superblock())
                    return false;

                *first_block = run_start;

                return true;
            }
        }
        else
        {
            run_length = 0;
        }
    }

    return false;
}

static bool free_run(uint64_t first, uint32_t count)
{
    if (!count)
        return true;

    if (first < g_superblock.data_start ||
        first >= g_superblock.backup_superblock ||
        count > g_superblock.backup_superblock - first)
        return false;

    for (uint32_t i = 0; i < count; ++i)
    {
        if (!bitmap_set(first + i, false))
            return false;
    }

    if (!flush_bitmap())
        return false;

    g_superblock.free_blocks += count;

    if (g_superblock.free_blocks > g_superblock.data_blocks)
        g_superblock.free_blocks = g_superblock.data_blocks;

    return update_superblock();
}

/* =========================================================
   INODE ALLOCATION
   ========================================================= */

static bool allocate_inode(uint64_t* number)
{
    if (!number)
        return false;

    a2fs::Inode inode{};

    for (uint64_t i = 2; i <= g_superblock.inode_count; ++i)
    {
        if (!read_inode(i, &inode))
            return false;

        if (inode.inode_number == 0 ||
            inode.object_type == a2fs::TypeFree)
        {
            *number = i;
            return true;
        }
    }

    return false;
}

static bool release_inode(uint64_t number)
{
    if (number <= 1 || number > g_superblock.inode_count)
        return false;

    a2fs::Inode empty{};

    empty.inode_number = number;
    empty.object_type = a2fs::TypeFree;

    return write_inode(&empty);
}

/* =========================================================
   DIRECTORY BLOCKS
   ========================================================= */

static bool ensure_directory_block(a2fs::Inode* directory)
{
    if (!directory ||
        directory->object_type != a2fs::TypeDirectory)
        return false;

    if (directory->extent_count == 1)
        return true;

    if (directory->extent_count != 0)
        return false;

    uint64_t block = 0;

    if (!allocate_run(1, &block))
        return false;

    uint8_t zero[BLOCK_SIZE] = {};

    if (!write_block(block, zero))
    {
        free_run(block, 1);
        return false;
    }

    directory->extent_count = 1;
    directory->extent_tree_root = 0;
    directory->allocated_bytes = BLOCK_SIZE;
    directory->file_size = 0;

    directory->inline_extents[0] = {};
    directory->inline_extents[0].logical_start = 0;
    directory->inline_extents[0].physical_start = block;
    directory->inline_extents[0].block_count = 1;

    directory->inline_extents[1] = {};

    if (!write_inode(directory))
        return false;

    return flush_device();
}

static bool get_directory_block(
    const a2fs::Inode* directory,
    uint64_t* block
)
{
    if (!directory || !block ||
        directory->object_type != a2fs::TypeDirectory)
        return false;

    if (directory->extent_count == 0)
    {
        *block = 0;
        return true;
    }

    if (directory->extent_count != 1 ||
        directory->inline_extents[0].block_count != 1)
        return false;

    *block = directory->inline_extents[0].physical_start;

    return true;
}

/*
 * Determine how much of a directory block is occupied.
 *
 * Older versions wrote directory entries without updating
 * inode.file_size. Scanning until the zeroed record terminator
 * allows those existing entries to remain visible.
 */
static Status directory_used_size(
    const a2fs::Inode* directory,
    uint32_t* used
)
{
    if (!directory || !used)
        return Status::INVALID_ARGUMENT;

    uint64_t block = 0;

    if (!get_directory_block(directory, &block))
        return Status::CORRUPT;

    if (!block)
    {
        *used = 0;
        return Status::OK;
    }

    if (!read_block(block, g_block_buffer))
        return Status::IO_ERROR;

    uint32_t offset = 0;

    while (offset + sizeof(a2fs::DirectoryEntryHeader) <= BLOCK_SIZE)
    {
        auto* entry =
            reinterpret_cast<a2fs::DirectoryEntryHeader*>(
                g_block_buffer + offset
            );

        if (entry->record_length == 0)
        {
            *used = offset;
            return Status::OK;
        }

        if (entry->record_length <
                sizeof(a2fs::DirectoryEntryHeader) ||
            entry->record_length > BLOCK_SIZE - offset ||
            entry->name_length > MAX_NAME_LENGTH ||
            entry->name_length >
                entry->record_length -
                sizeof(a2fs::DirectoryEntryHeader))
            return Status::CORRUPT;

        offset += entry->record_length;
    }

    if (offset == BLOCK_SIZE)
    {
        *used = BLOCK_SIZE;
        return Status::OK;
    }

    return Status::CORRUPT;
}

/* =========================================================
   DIRECTORY LOOKUP
   ========================================================= */

static Status find_entry(
    uint64_t directory_number,
    const char* name,
    uint64_t* result_inode,
    uint32_t* result_offset
)
{
    if (!valid_name(name))
        return Status::INVALID_ARGUMENT;

    a2fs::Inode directory{};

    if (!read_inode(directory_number, &directory))
        return Status::IO_ERROR;

    if (directory.object_type != a2fs::TypeDirectory)
        return Status::NOT_DIRECTORY;

    uint64_t block = 0;

    if (!get_directory_block(&directory, &block))
        return Status::CORRUPT;

    if (!block)
        return Status::FILE_NOT_FOUND;

    uint32_t used = 0;

    Status size_status =
        directory_used_size(&directory, &used);

    if (size_status != Status::OK)
        return size_status;

    if (!read_block(block, g_block_buffer))
        return Status::IO_ERROR;

    uint32_t wanted_length = string_length(name);
    uint32_t offset = 0;

    while (offset < used)
    {
        if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
            return Status::CORRUPT;

        auto* entry =
            reinterpret_cast<a2fs::DirectoryEntryHeader*>(
                g_block_buffer + offset
            );

        if (entry->record_length <
                sizeof(a2fs::DirectoryEntryHeader) ||
            entry->record_length > used - offset ||
            entry->name_length > MAX_NAME_LENGTH ||
            entry->name_length >
                entry->record_length -
                sizeof(a2fs::DirectoryEntryHeader))
            return Status::CORRUPT;

        const char* entry_name =
            reinterpret_cast<const char*>(entry) +
            sizeof(a2fs::DirectoryEntryHeader);

        bool match = entry->name_length == wanted_length;

        if (match)
        {
            for (uint32_t i = 0; i < wanted_length; ++i)
            {
                if (entry_name[i] != name[i])
                {
                    match = false;
                    break;
                }
            }
        }

        if (match)
        {
            if (result_inode)
                *result_inode = entry->inode_number;

            if (result_offset)
                *result_offset = offset;

            return Status::OK;
        }

        offset += entry->record_length;
    }

    return Status::FILE_NOT_FOUND;
}

/* =========================================================
   DIRECTORY ENTRY INSERTION
   ========================================================= */

static Status add_entry(
    uint64_t directory_number,
    const char* name,
    uint64_t child_number,
    uint8_t object_type
)
{
    if (!valid_name(name))
        return Status::INVALID_ARGUMENT;

    uint64_t existing = 0;

    Status lookup = find_entry(
        directory_number,
        name,
        &existing,
        nullptr
    );

    if (lookup == Status::OK)
        return Status::FILE_EXISTS;

    if (lookup != Status::FILE_NOT_FOUND)
        return lookup;

    a2fs::Inode directory{};

    if (!read_inode(directory_number, &directory))
        return Status::IO_ERROR;

    if (directory.object_type != a2fs::TypeDirectory)
        return Status::NOT_DIRECTORY;

    if (!ensure_directory_block(&directory))
        return Status::NO_SPACE;

    if (!read_inode(directory_number, &directory))
        return Status::IO_ERROR;

    uint64_t block = 0;

    if (!get_directory_block(&directory, &block) || !block)
        return Status::CORRUPT;

    uint32_t used = 0;

    Status size_status =
        directory_used_size(&directory, &used);

    if (size_status != Status::OK)
        return size_status;

    uint32_t name_len = string_length(name);

    uint32_t record_size =
        (sizeof(a2fs::DirectoryEntryHeader) +
         name_len + 3u) & ~3u;

    if (used + record_size > BLOCK_SIZE)
        return Status::DIRECTORY_FULL;

    if (!read_block(block, g_block_buffer))
        return Status::IO_ERROR;

    uint32_t offset = used;

    auto* entry =
        reinterpret_cast<a2fs::DirectoryEntryHeader*>(
            g_block_buffer + offset
        );

    *entry = {};

    entry->inode_number = child_number;
    entry->record_length =
        static_cast<uint16_t>(record_size);
    entry->name_length =
        static_cast<uint16_t>(name_len);
    entry->object_type = object_type;

    char* destination =
        reinterpret_cast<char*>(entry) +
        sizeof(a2fs::DirectoryEntryHeader);

    for (uint32_t i = 0; i < name_len; ++i)
        destination[i] = name[i];

    for (uint32_t i = name_len;
         i < record_size - sizeof(a2fs::DirectoryEntryHeader);
         ++i)
        destination[i] = 0;

    if (!write_block(block, g_block_buffer))
        return Status::IO_ERROR;

    directory.file_size = used + record_size;

    if (!write_inode(&directory) || !flush_device())
        return Status::IO_ERROR;

    return Status::OK;
}

/* =========================================================
   DIRECTORY ENTRY REMOVAL
   ========================================================= */

static Status remove_entry(
    uint64_t directory_number,
    const char* name
)
{
    uint64_t child = 0;
    uint32_t offset = 0;

    Status status = find_entry(
        directory_number,
        name,
        &child,
        &offset
    );

    if (status != Status::OK)
        return status;

    a2fs::Inode directory{};

    if (!read_inode(directory_number, &directory))
        return Status::IO_ERROR;

    uint64_t block = 0;

    if (!get_directory_block(&directory, &block) || !block)
        return Status::CORRUPT;

    uint32_t used = 0;

    status = directory_used_size(&directory, &used);

    if (status != Status::OK)
        return status;

    if (!read_block(block, g_block_buffer))
        return Status::IO_ERROR;

    if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
        return Status::CORRUPT;

    auto* entry =
        reinterpret_cast<a2fs::DirectoryEntryHeader*>(
            g_block_buffer + offset
        );

    uint32_t record_size = entry->record_length;

    if (record_size < sizeof(a2fs::DirectoryEntryHeader) ||
        record_size > used - offset)
        return Status::CORRUPT;

    uint32_t remaining = used - offset - record_size;

    for (uint32_t i = 0; i < remaining; ++i)
    {
        g_block_buffer[offset + i] =
            g_block_buffer[offset + record_size + i];
    }

    uint32_t new_size = used - record_size;

    for (uint32_t i = new_size; i < BLOCK_SIZE; ++i)
        g_block_buffer[i] = 0;

    if (!write_block(block, g_block_buffer))
        return Status::IO_ERROR;

    directory.file_size = new_size;

    if (!write_inode(&directory) || !flush_device())
        return Status::IO_ERROR;

    return Status::OK;
}

/* =========================================================
   PATH PARSING
   ========================================================= */

static bool next_component(
    const char** cursor,
    char* output
)
{
    while (**cursor == '/')
        ++(*cursor);

    if (**cursor == 0)
        return false;

    uint32_t length = 0;

    while (**cursor && **cursor != '/')
    {
        if (length >= MAX_NAME_LENGTH)
            return false;

        output[length++] = **cursor;
        ++(*cursor);
    }

    output[length] = 0;

    return true;
}

static Status resolve_path(
    const char* path,
    uint64_t* result
)
{
    if (!path || !*path || !result)
        return Status::INVALID_ARGUMENT;

    if (string_length(path) > MAX_PATH_LENGTH)
        return Status::PATH_TOO_LONG;

    uint64_t current =
        path[0] == '/' ? g_superblock.root_inode :
                         g_current_directory;

    const char* cursor = path;
    char component[MAX_NAME_LENGTH + 1];

    while (next_component(&cursor, component))
    {
        if (string_equal(component, "."))
            continue;

        if (string_equal(component, ".."))
        {
            a2fs::Inode inode{};

            if (!read_inode(current, &inode))
                return Status::IO_ERROR;

            current = inode.parent_inode
                ? inode.parent_inode
                : g_superblock.root_inode;

            continue;
        }

        a2fs::Inode directory{};

        if (!read_inode(current, &directory))
            return Status::IO_ERROR;

        if (directory.object_type != a2fs::TypeDirectory)
            return Status::NOT_DIRECTORY;

        uint64_t child = 0;

        Status status = find_entry(
            current,
            component,
            &child,
            nullptr
        );

        if (status != Status::OK)
            return status;

        current = child;
    }

    *result = current;

    return Status::OK;
}

static Status resolve_parent(
    const char* path,
    uint64_t* parent_number,
    char* leaf
)
{
    if (!path || !*path || !parent_number || !leaf)
        return Status::INVALID_ARGUMENT;

    uint32_t length = string_length(path);

    if (length > MAX_PATH_LENGTH)
        return Status::PATH_TOO_LONG;

    char copy[MAX_PATH_LENGTH + 1];

    string_copy(copy, path);

    while (length > 1 && copy[length - 1] == '/')
        copy[--length] = 0;

    int32_t slash = -1;

    for (uint32_t i = 0; i < length; ++i)
    {
        if (copy[i] == '/')
            slash = static_cast<int32_t>(i);
    }

    const char* parent_path = ".";

    if (slash >= 0)
    {
        if (slash == 0)
        {
            parent_path = "/";
        }
        else
        {
            copy[slash] = 0;
            parent_path = copy;
        }

        string_copy(leaf, copy + slash + 1);
    }
    else
    {
        string_copy(leaf, copy);
    }

    if (!valid_name(leaf))
        return Status::INVALID_ARGUMENT;

    return resolve_path(parent_path, parent_number);
}

/* =========================================================
   FILE CREATION
   ========================================================= */

static Status create_file(
    uint64_t parent,
    const char* name,
    uint64_t* result
)
{
    uint64_t inode_number = 0;

    if (!allocate_inode(&inode_number))
        return Status::NO_SPACE;

    a2fs::Inode inode{};

    inode.inode_number = inode_number;
    inode.generation = 1;
    inode.object_type = a2fs::TypeRegular;
    inode.mode = 0644;
    inode.link_count = 1;
    inode.parent_inode = parent;

    if (!write_inode(&inode))
        return Status::IO_ERROR;

    Status status = add_entry(
        parent,
        name,
        inode_number,
        a2fs::TypeRegular
    );

    if (status != Status::OK)
    {
        release_inode(inode_number);
        return status;
    }

    *result = inode_number;

    return Status::OK;
}

/* =========================================================
   READ FILE
   ========================================================= */

Status read(
    const char* filename,
    void* buffer,
    uint64_t capacity,
    uint64_t* bytes_read
)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    if (!filename || !*filename || !buffer || !bytes_read)
        return Status::INVALID_ARGUMENT;

    *bytes_read = 0;

    uint64_t inode_number = 0;

    Status status = resolve_path(filename, &inode_number);

    if (status != Status::OK)
        return status;

    a2fs::Inode inode{};

    if (!read_inode(inode_number, &inode))
        return Status::IO_ERROR;

    if (inode.object_type == a2fs::TypeDirectory)
        return Status::IS_DIRECTORY;

    if (inode.object_type != a2fs::TypeRegular)
        return Status::UNSUPPORTED;

    if (inode.file_size > capacity)
        return Status::FILE_TOO_LARGE;

    if (inode.file_size == 0)
        return Status::OK;

    if (inode.extent_count != 1 ||
        inode.inline_extents[0].block_count == 0)
        return Status::UNSUPPORTED;

    uint64_t remaining = inode.file_size;
    uint64_t output_offset = 0;

    uint64_t physical =
        inode.inline_extents[0].physical_start;

    uint64_t extent_blocks =
        inode.inline_extents[0].block_count;

    uint64_t required_blocks =
        (inode.file_size + BLOCK_SIZE - 1) / BLOCK_SIZE;

    if (required_blocks > extent_blocks)
        return Status::CORRUPT;

    while (remaining)
    {
        if (!read_block(physical++, g_block_buffer))
            return Status::IO_ERROR;

        uint32_t amount = remaining > BLOCK_SIZE
            ? BLOCK_SIZE
            : static_cast<uint32_t>(remaining);

        uint8_t* output =
            static_cast<uint8_t*>(buffer) + output_offset;

        for (uint32_t i = 0; i < amount; ++i)
            output[i] = g_block_buffer[i];

        remaining -= amount;
        output_offset += amount;
    }

    *bytes_read = inode.file_size;

    return Status::OK;
}

/* =========================================================
   WRITE FILE
   ========================================================= */

Status write(
    const char* filename,
    const void* buffer,
    uint64_t length
)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    if (!filename || !*filename || (!buffer && length))
        return Status::INVALID_ARGUMENT;

    if (length > UINT32_MAX * static_cast<uint64_t>(BLOCK_SIZE))
        return Status::FILE_TOO_LARGE;

    uint64_t parent = 0;
    char leaf[MAX_NAME_LENGTH + 1];

    Status status = resolve_parent(
        filename,
        &parent,
        leaf
    );

    if (status != Status::OK)
        return status;

    uint64_t inode_number = 0;

    status = find_entry(
        parent,
        leaf,
        &inode_number,
        nullptr
    );

    if (status == Status::FILE_NOT_FOUND)
    {
        status = create_file(parent, leaf, &inode_number);

        if (status != Status::OK)
            return status;
    }
    else if (status != Status::OK)
    {
        return status;
    }

    a2fs::Inode inode{};

    if (!read_inode(inode_number, &inode))
        return Status::IO_ERROR;

    if (inode.object_type == a2fs::TypeDirectory)
        return Status::IS_DIRECTORY;

    if (inode.object_type != a2fs::TypeRegular)
        return Status::UNSUPPORTED;

    uint32_t blocks_needed = static_cast<uint32_t>(
        (length + BLOCK_SIZE - 1) / BLOCK_SIZE
    );

    uint64_t new_start = 0;

    if (blocks_needed)
    {
        if (!allocate_run(blocks_needed, &new_start))
            return Status::NO_SPACE;

        const uint8_t* input =
            static_cast<const uint8_t*>(buffer);

        uint64_t remaining = length;

        for (uint32_t i = 0; i < blocks_needed; ++i)
        {
            uint8_t block_buffer[BLOCK_SIZE] = {};

            uint32_t amount = remaining > BLOCK_SIZE
                ? BLOCK_SIZE
                : static_cast<uint32_t>(remaining);

            for (uint32_t j = 0; j < amount; ++j)
                block_buffer[j] = input[j];

            if (!write_block(new_start + i, block_buffer))
            {
                free_run(new_start, blocks_needed);
                return Status::IO_ERROR;
            }

            input += amount;
            remaining -= amount;
        }
    }

    uint64_t old_start = 0;
    uint32_t old_count = 0;

    if (inode.extent_count == 1)
    {
        old_start = inode.inline_extents[0].physical_start;
        old_count = inode.inline_extents[0].block_count;
    }
    else if (inode.extent_count > 1)
    {
        if (blocks_needed)
            free_run(new_start, blocks_needed);

        return Status::UNSUPPORTED;
    }

    inode.file_size = length;
    inode.allocated_bytes =
        static_cast<uint64_t>(blocks_needed) * BLOCK_SIZE;

    inode.extent_count = blocks_needed ? 1 : 0;
    inode.extent_tree_root = 0;

    inode.inline_extents[0] = {};
    inode.inline_extents[1] = {};

    if (blocks_needed)
    {
        inode.inline_extents[0].logical_start = 0;
        inode.inline_extents[0].physical_start = new_start;
        inode.inline_extents[0].block_count = blocks_needed;
    }

    if (!write_inode(&inode) || !flush_device())
    {
        if (blocks_needed)
            free_run(new_start, blocks_needed);

        return Status::IO_ERROR;
    }

    if (old_count && !free_run(old_start, old_count))
        return Status::IO_ERROR;

    return flush_device() ? Status::OK : Status::IO_ERROR;
}

/* =========================================================
   MAKE DIRECTORY
   ========================================================= */

Status mkdir(const char* path)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    uint64_t parent = 0;
    char leaf[MAX_NAME_LENGTH + 1];

    Status status = resolve_parent(path, &parent, leaf);

    if (status != Status::OK)
        return status;

    uint64_t existing = 0;

    status = find_entry(parent, leaf, &existing, nullptr);

    if (status == Status::OK)
        return Status::FILE_EXISTS;

    if (status != Status::FILE_NOT_FOUND)
        return status;

    uint64_t inode_number = 0;

    if (!allocate_inode(&inode_number))
        return Status::NO_SPACE;

    a2fs::Inode directory{};

    directory.inode_number = inode_number;
    directory.generation = 1;
    directory.object_type = a2fs::TypeDirectory;
    directory.mode = 0755;
    directory.link_count = 2;
    directory.parent_inode = parent;

    if (!write_inode(&directory))
        return Status::IO_ERROR;

    if (!ensure_directory_block(&directory))
    {
        release_inode(inode_number);
        return Status::NO_SPACE;
    }

    status = add_entry(
        parent,
        leaf,
        inode_number,
        a2fs::TypeDirectory
    );

    if (status != Status::OK)
    {
        if (directory.extent_count == 1)
        {
            free_run(
                directory.inline_extents[0].physical_start,
                1
            );
        }

        release_inode(inode_number);

        return status;
    }

    return flush_device() ? Status::OK : Status::IO_ERROR;
}

/* =========================================================
   REMOVE FILE
   ========================================================= */

Status rmfil(const char* path)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    uint64_t parent = 0;
    char leaf[MAX_NAME_LENGTH + 1];

    Status status = resolve_parent(path, &parent, leaf);

    if (status != Status::OK)
        return status;

    uint64_t inode_number = 0;

    status = find_entry(
        parent,
        leaf,
        &inode_number,
        nullptr
    );

    if (status != Status::OK)
        return status;

    a2fs::Inode inode{};

    if (!read_inode(inode_number, &inode))
        return Status::IO_ERROR;

    if (inode.object_type == a2fs::TypeDirectory)
        return Status::IS_DIRECTORY;

    if (inode.object_type != a2fs::TypeRegular)
        return Status::UNSUPPORTED;

    if (inode.extent_count > 1)
        return Status::UNSUPPORTED;

    status = remove_entry(parent, leaf);

    if (status != Status::OK)
        return status;

    if (inode.extent_count == 1)
    {
        if (!free_run(
            inode.inline_extents[0].physical_start,
            inode.inline_extents[0].block_count))
            return Status::IO_ERROR;
    }

    if (!release_inode(inode_number))
        return Status::IO_ERROR;

    return flush_device() ? Status::OK : Status::IO_ERROR;
}

/* =========================================================
   REMOVE EMPTY DIRECTORY
   ========================================================= */

Status rmdir(const char* path)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    uint64_t parent = 0;
    char leaf[MAX_NAME_LENGTH + 1];

    Status status = resolve_parent(path, &parent, leaf);

    if (status != Status::OK)
        return status;

    uint64_t inode_number = 0;

    status = find_entry(
        parent,
        leaf,
        &inode_number,
        nullptr
    );

    if (status != Status::OK)
        return status;

    if (inode_number == g_superblock.root_inode ||
        inode_number == g_current_directory)
        return Status::INVALID_ARGUMENT;

    a2fs::Inode directory{};

    if (!read_inode(inode_number, &directory))
        return Status::IO_ERROR;

    if (directory.object_type != a2fs::TypeDirectory)
        return Status::NOT_DIRECTORY;

    if (directory.extent_count > 1)
        return Status::UNSUPPORTED;

    uint32_t used = 0;

    status = directory_used_size(&directory, &used);

    if (status != Status::OK)
        return status;

    if (used != 0)
        return Status::DIRECTORY_NOT_EMPTY;

    status = remove_entry(parent, leaf);

    if (status != Status::OK)
        return status;

    if (directory.extent_count == 1)
    {
        if (!free_run(
            directory.inline_extents[0].physical_start,
            directory.inline_extents[0].block_count))
            return Status::IO_ERROR;
    }

    if (!release_inode(inode_number))
        return Status::IO_ERROR;

    return flush_device() ? Status::OK : Status::IO_ERROR;
}

/* =========================================================
   NORMALIZE CURRENT PATH
   ========================================================= */

static Status normalize_path(
    const char* path,
    char* output
)
{
    if (!path || !*path || !output)
        return Status::INVALID_ARGUMENT;

    char result[MAX_PATH_LENGTH + 1];

    if (path[0] == '/')
    {
        result[0] = '/';
        result[1] = 0;
    }
    else
    {
        string_copy(result, g_current_path);
    }

    const char* cursor = path;
    char component[MAX_NAME_LENGTH + 1];

    while (next_component(&cursor, component))
    {
        if (string_equal(component, "."))
            continue;

        if (string_equal(component, ".."))
        {
            uint32_t length = string_length(result);

            if (length > 1)
            {
                while (length > 1 && result[length - 1] != '/')
                    result[--length] = 0;

                if (length > 1 && result[length - 1] == '/')
                    result[--length] = 0;

                if (length == 0)
                    string_copy(result, "/");
            }

            continue;
        }

        uint32_t length = string_length(result);
        uint32_t component_length = string_length(component);

        uint32_t separator =
            (length == 1 && result[0] == '/') ? 0 : 1;

        if (length + separator + component_length >
            MAX_PATH_LENGTH)
            return Status::PATH_TOO_LONG;

        if (separator)
            result[length++] = '/';

        for (uint32_t i = 0; i < component_length; ++i)
            result[length++] = component[i];

        result[length] = 0;
    }

    string_copy(output, result);

    return Status::OK;
}

/* =========================================================
   CHANGE DIRECTORY
   ========================================================= */

Status chdir(const char* path)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    uint64_t inode_number = 0;

    Status status = resolve_path(path, &inode_number);

    if (status != Status::OK)
        return status;

    a2fs::Inode inode{};

    if (!read_inode(inode_number, &inode))
        return Status::IO_ERROR;

    if (inode.object_type != a2fs::TypeDirectory)
        return Status::NOT_DIRECTORY;

    char new_path[MAX_PATH_LENGTH + 1];

    status = normalize_path(path, new_path);

    if (status != Status::OK)
        return status;

    g_current_directory = inode_number;

    string_copy(g_current_path, new_path);

    return Status::OK;
}

const char* current_path()
{
    return g_current_path;
}



/* =========================================================
   LIST DIRECTORY
   ========================================================= */

Status list(
    const char* path,
    char* buffer,
    uint64_t capacity,
    uint64_t* bytes_written
)
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    if (!buffer || !capacity || !bytes_written)
        return Status::INVALID_ARGUMENT;

    *bytes_written = 0;
    buffer[0] = 0;

    /* An empty path means the current directory. */
    if (!path || !*path)
        path = ".";

    uint64_t inode_number = 0;

    Status status = resolve_path(path, &inode_number);

    if (status != Status::OK)
        return status;

    a2fs::Inode directory{};

    if (!read_inode(inode_number, &directory))
        return Status::IO_ERROR;

    if (directory.object_type != a2fs::TypeDirectory)
        return Status::NOT_DIRECTORY;

    uint64_t block = 0;

    if (!get_directory_block(&directory, &block))
        return Status::CORRUPT;

    if (!block)
        return Status::OK;

    uint32_t used = 0;

    status = directory_used_size(&directory, &used);

    if (status != Status::OK)
        return status;

    if (!read_block(block, g_block_buffer))
        return Status::IO_ERROR;

    uint32_t offset = 0;
    uint64_t output = 0;

    while (offset < used)
    {
        if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
            return Status::CORRUPT;

        const auto* entry =
            reinterpret_cast<const a2fs::DirectoryEntryHeader*>(
                g_block_buffer + offset
            );

        if (entry->record_length <
                sizeof(a2fs::DirectoryEntryHeader) ||
            entry->record_length > used - offset ||
            entry->name_length > MAX_NAME_LENGTH ||
            entry->name_length >
                entry->record_length -
                sizeof(a2fs::DirectoryEntryHeader))
            return Status::CORRUPT;

        const char* name =
            reinterpret_cast<const char*>(entry) +
            sizeof(a2fs::DirectoryEntryHeader);

        uint64_t required = entry->name_length + 1;

        bool is_directory =
            entry->object_type == a2fs::TypeDirectory;

        if (is_directory)
            ++required;

        if (output + required + 1 > capacity)
            return Status::FILE_TOO_LARGE;

        for (uint32_t i = 0; i < entry->name_length; ++i)
            buffer[output++] = name[i];

        if (is_directory)
            buffer[output++] = '/';

        buffer[output++] = '\n';

        offset += entry->record_length;
    }

    buffer[output] = 0;
    *bytes_written = output;

    return Status::OK;
}



/* =========================================================
   MOUNT
   ========================================================= */

Status mount(Storage::BlockDevice* device)
{
    if (!device || !device->initialized)
        return Status::INVALID_ARGUMENT;

    if (device->sector_size != SECTOR_SIZE)
        return Status::UNSUPPORTED;

    if (device->read_only)
        return Status::UNSUPPORTED;

    if (device->sector_count < SECTORS_PER_BLOCK * 4)
        return Status::INVALID_ARGUMENT;

    g_device = device;
    g_mounted = false;

    g_bitmap_cached_block = UINT64_MAX;
    g_bitmap_dirty = false;

    uint8_t buffer[BLOCK_SIZE] = {};

    if (Storage::read_blocks(
        device,
        SECTORS_PER_BLOCK,
        SECTORS_PER_BLOCK,
        buffer) != Storage::BlockStatus::OK)
    {
        g_device = nullptr;
        return Status::IO_ERROR;
    }

    auto* sb =
        reinterpret_cast<a2fs::Superblock*>(buffer);

    if (!a2fs::validate_superblock(
        sb,
        sizeof(a2fs::Superblock)))
    {
        g_device = nullptr;
        return Status::INVALID_FILESYSTEM;
    }

    if (sb->major_version != a2fs::kMajorVersion ||
        sb->block_size != BLOCK_SIZE ||
        sb->total_blocks >
            device->sector_count / SECTORS_PER_BLOCK ||
        sb->backup_superblock >= sb->total_blocks ||
        sb->data_start >= sb->backup_superblock ||
        sb->bitmap_start < 2 ||
        sb->inode_table_start <
            sb->bitmap_start + sb->bitmap_blocks ||
        sb->data_start <
            sb->inode_table_start + sb->inode_table_blocks ||
        sb->root_inode == 0 ||
        sb->root_inode > sb->inode_count)
    {
        g_device = nullptr;
        return Status::INVALID_FILESYSTEM;
    }

    if (sb->volume_state == a2fs::StateRecoveryRequired)
    {
        g_device = nullptr;
        return Status::CORRUPT;
    }

    g_superblock = *sb;
    g_mounted = true;

    g_current_directory = g_superblock.root_inode;
    string_copy(g_current_path, "/");

    g_superblock.volume_state = a2fs::StateDirty;

    if (!update_superblock())
    {
        g_mounted = false;
        g_device = nullptr;
        return Status::IO_ERROR;
    }

    return Status::OK;
}

/* =========================================================
   UNMOUNT
   ========================================================= */

Status unmount()
{
    if (!g_mounted)
        return Status::NOT_MOUNTED;

    if (!flush_bitmap() || !flush_device())
        return Status::IO_ERROR;

    g_superblock.volume_state = a2fs::StateClean;

    if (!update_superblock())
        return Status::IO_ERROR;

    g_mounted = false;
    g_device = nullptr;

    g_current_directory = 1;
    string_copy(g_current_path, "/");

    return Status::OK;
}

bool is_mounted()
{
    return g_mounted;
}

/* =========================================================
   STATUS STRINGS
   ========================================================= */

const char* status_string(Status status)
{
    switch (status)
    {
        case Status::OK:
            return "OK";

        case Status::NOT_MOUNTED:
            return "Filesystem is not mounted";

        case Status::INVALID_ARGUMENT:
            return "Invalid argument";

        case Status::IO_ERROR:
            return "Disk I/O error";

        case Status::INVALID_FILESYSTEM:
            return "Invalid A2FS volume";

        case Status::UNSUPPORTED:
            return "Operation not supported";

        case Status::NO_SPACE:
            return "No space or inodes available";

        case Status::FILE_NOT_FOUND:
            return "File or directory not found";

        case Status::FILE_EXISTS:
            return "File or directory already exists";

        case Status::DIRECTORY_FULL:
            return "Directory is full";

        case Status::FILE_TOO_LARGE:
            return "File is too large";

        case Status::CORRUPT:
            return "Filesystem is corrupt or requires recovery";

        case Status::NOT_DIRECTORY:
            return "Not a directory";

        case Status::IS_DIRECTORY:
            return "Is a directory";

        case Status::DIRECTORY_NOT_EMPTY:
            return "Directory is not empty";

        case Status::PATH_TOO_LONG:
            return "Path is too long";

        default:
            return "Unknown filesystem error";
    }
}

}
}
