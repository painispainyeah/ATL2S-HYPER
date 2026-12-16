
#include <stdint.h>
#include <stddef.h>

#include "shell.hpp"
#include "copy.hpp"

#include "../../kernel/core/console.hpp"
#include "../../kernel/include/atl2s/keyboard.hpp"
#include "../../kernel/drivers/storage/a2fs.hpp"
#include "../../kernel/drivers/storage/ata_pio.hpp"
#include "../../kernel/include/atl2s/process.hpp"

static char line[256];
static const char* active_about = "ATL2S HYPER";
static const char* active_version = "0.2.0-dev";
static ShellCallback active_halt = nullptr;
static ShellCallback active_reboot = nullptr;
static bool executing_from_gui_terminal = false;
static char file_buffer[4096];

static constexpr uint64_t PROGRAM_BUFFER_SIZE = 16ULL * 1024 * 1024;

static uint8_t program_buffer[PROGRAM_BUFFER_SIZE];

/*
 * Recursive deletion path stack.
 *
 * A2FS paths are limited to 255 characters.
 * Static storage avoids large recursive stack allocations.
 */
static char delete_paths[128][256];

#pragma pack(push, 1)

struct A2EXHeader
{
    char magic[4];

    uint16_t major_version;
    uint16_t minor_version;

    uint32_t header_size;

    uint16_t architecture;
    uint16_t abi_version;

    uint32_t flags;

    uint64_t payload_offset;
    uint64_t payload_size;

    uint32_t payload_crc32c;
    uint32_t header_crc32c;

    uint8_t reserved[20];
};

#pragma pack(pop)

static_assert(sizeof(A2EXHeader) == 64,
              "A2EX header must be 64 bytes");

/* =========================================================
   BASIC STRING AND INTEGER HELPERS
   ========================================================= */

static uint16_t read16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

static uint32_t read32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static uint64_t read64(const uint8_t* p)
{
    return static_cast<uint64_t>(read32(p)) |
           (static_cast<uint64_t>(read32(p + 4)) << 32);
}

static uint32_t shell_length(const char* text)
{
    uint32_t length = 0;

    if (!text)
        return 0;

    while (text[length])
        ++length;

    return length;
}

static void shell_copy(
    char* destination,
    const char* source
)
{
    while (*source)
        *destination++ = *source++;

    *destination = 0;
}

static bool shell_equal(const char* a, const char* b)
{
    if (!a || !b)
        return false;

    while (*a && *b && *a == *b)
    {
        ++a;
        ++b;
    }

    return *a == 0 && *b == 0;
}

static bool shell_starts_with(
    const char* text,
    const char* prefix
)
{
    while (*prefix)
    {
        if (*text != *prefix)
            return false;

        ++text;
        ++prefix;
    }

    return true;
}

static uint32_t crc32c(
    const void* data,
    uint64_t length
)
{
    const auto* bytes =
        static_cast<const uint8_t*>(data);

    uint32_t crc = ~0u;

    for (uint64_t i = 0; i < length; ++i)
    {
        crc ^= bytes[i];

        for (unsigned bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^
                (0x82F63B78u & (0u - (crc & 1u)));
        }
    }

    return ~crc;
}

static void print_number(uint64_t value)
{
    char buffer[24];
    unsigned count = 0;

    if (value == 0)
    {
        console_put('0');
        return;
    }

    while (value && count < sizeof(buffer))
    {
        buffer[count++] =
            static_cast<char>('0' + value % 10);

        value /= 10;
    }

    while (count)
        console_put(buffer[--count]);
}

static bool parse_process_id(const char* text, uint64_t* value)
{
    if (!text || !value)
        return false;

    while (*text == ' ' || *text == '\\t')
        ++text;

    if (*text < '0' || *text > '9')
        return false;

    uint64_t result = 0;
    while (*text >= '0' && *text <= '9')
    {
        const uint64_t digit = static_cast<uint64_t>(*text - '0');
        if (result > (UINT64_MAX - digit) / 10)
            return false;
        result = result * 10 + digit;
        ++text;
    }

    while (*text == ' ' || *text == '\\t')
        ++text;

    if (*text)
        return false;

    *value = result;
    return result != 0;
}

static void execute_process_list()
{
    ATL2S::Process::ProcessInfo items[16] = {};
    const uint64_t count = ATL2S::Process::snapshot(items, 16);

    console_write("PID      STATE     NAME\\n");
    for (uint64_t i = 0; i < count; ++i)
    {
        print_number(items[i].pid);
        console_write("      ");
        console_write(items[i].state == 2 ? "RUNNING   " : "RUNNABLE  ");
        console_write(items[i].name);
        console_put('\\n');
    }

    if (!count)
        console_write("No user processes are running.\\n");
}

static void execute_process_kill(const char* arguments)
{
    uint64_t pid = 0;
    if (!parse_process_id(arguments, &pid))
    {
        console_write("Usage: kill PID\\n");
        return;
    }

    const int64_t result = ATL2S::Process::terminate(pid);
    if (result == 0)
    {
        console_write("Termination requested for PID ");
        print_number(pid);
        console_write(".\\n");
    }
    else if (result == 1)
    {
        console_write("Use EXIT to close the current application.\\n");
    }
    else
    {
        console_write("No such process.\\n");
    }
}

/* =========================================================
   SHELL OUTPUT
   ========================================================= */

static void shell_prompt(const char* edition)
{
    console_write("ATL2S ");
    console_write(edition);

    if (ATL2S::A2FS::is_mounted())
    {
        console_write(":");
        console_write(ATL2S::A2FS::current_path());
    }

    console_write("> ");
}

static void print_status(ATL2S::A2FS::Status status)
{
    if (status == ATL2S::A2FS::Status::OK)
    {
        console_write("OK\n");
    }
    else
    {
        console_write("Error: ");
        console_write(ATL2S::A2FS::status_string(status));
        console_put('\n');
    }
}

/* =========================================================
   FILE COMMANDS
   ========================================================= */

static void execute_read(const char* filename)
{
    uint64_t bytes_read = 0;

    ATL2S::A2FS::Status status = ATL2S::A2FS::read(
        filename,
        file_buffer,
        sizeof(file_buffer) - 1,
        &bytes_read
    );

    if (status != ATL2S::A2FS::Status::OK)
    {
        print_status(status);
        return;
    }

    file_buffer[bytes_read] = 0;

    console_write(file_buffer);

    if (!bytes_read || file_buffer[bytes_read - 1] != '\n')
        console_put('\n');
}

static void execute_write(char* arguments)
{
    char* filename = arguments;

    while (*arguments &&
           *arguments != ' ' &&
           *arguments != '\t')
    {
        ++arguments;
    }

    if (!*arguments)
    {
        console_write("Usage: write filename text\n");
        return;
    }

    *arguments++ = 0;

    while (*arguments == ' ' || *arguments == '\t')
        ++arguments;

    if (!*filename || !*arguments)
    {
        console_write("Usage: write filename text\n");
        return;
    }

    uint32_t length = shell_length(arguments);

    print_status(ATL2S::A2FS::write(
        filename,
        arguments,
        length
    ));
}

static void execute_copy(char* arguments)
{
    if (!ATL2S::A2FS::is_mounted())
    {
        console_write("A2FS is not mounted.\n");
        return;
    }

    if (!arguments || !*arguments)
    {
        console_write("Usage: cpy SOURCE DESTINATION\n");
        return;
    }

    char* source = arguments;

    while (*arguments &&
           *arguments != ' ' &&
           *arguments != '\t')
    {
        ++arguments;
    }

    if (!*arguments)
    {
        console_write("Usage: cpy SOURCE DESTINATION\n");
        return;
    }

    *arguments++ = 0;

    while (*arguments == ' ' || *arguments == '\t')
        ++arguments;

    if (!*source || !*arguments)
    {
        console_write("Usage: cpy SOURCE DESTINATION\n");
        return;
    }

    uint64_t copied = 0;

    ATL2S::A2FS::Status status = ATL2S::Shell::copy_file(
        source,
        arguments,
        program_buffer,
        sizeof(program_buffer),
        &copied
    );

    print_status(status);

    if (status == ATL2S::A2FS::Status::OK)
    {
        console_write("Copied ");
        print_number(copied);
        console_write(" bytes.\n");
    }
}

static void execute_path_command(
    const char* command_name,
    const char* path,
    ATL2S::A2FS::Status (*operation)(const char*)
)
{
    if (!path || !*path)
    {
        console_write("Usage: ");
        console_write(command_name);
        console_write(" path\n");
        return;
    }

    print_status(operation(path));
}

static void execute_ls(const char* path)
{
    uint64_t bytes_written = 0;

    ATL2S::A2FS::Status status = ATL2S::A2FS::list(
        path && *path ? path : ".",
        file_buffer,
        sizeof(file_buffer),
        &bytes_written
    );

    if (status != ATL2S::A2FS::Status::OK)
    {
        print_status(status);
        return;
    }

    if (bytes_written)
        console_write(file_buffer);
}

/* =========================================================
   A2FS COMMAND
   ========================================================= */

static void execute_a2fs(char* arguments)
{
    if (shell_equal(arguments, "mount"))
    {
        if (ATL2S::A2FS::is_mounted())
        {
            console_write("A2FS is already mounted.\n");
            return;
        }

        ATL2S::Storage::BlockDevice* device =
            ATL2S::Storage::ata_pio_get_block_device();

        if (!device)
        {
            console_write("No ATA block device available.\n");
            return;
        }

        print_status(ATL2S::A2FS::mount(device));
        return;
    }

    if (shell_equal(arguments, "unmount"))
    {
        print_status(ATL2S::A2FS::unmount());
        return;
    }

    if (ATL2S::A2FS::is_mounted())
        console_write("A2FS 1.0: mounted\n");
    else
        console_write("A2FS 1.0: not mounted\n");

    console_write("Commands: a2fs mount, a2fs unmount\n");
}

/* =========================================================
   PATH NORMALIZATION FOR SAFE RECURSIVE REMOVAL
   ========================================================= */

static bool append_path_component(
    char* output,
    uint32_t* length,
    const char* component,
    uint32_t component_length
)
{
    if (!output || !length || !component)
        return false;

    if (!component_length)
        return true;

    if (component_length == 1 && component[0] == '.')
        return true;

    if (component_length == 2 &&
        component[0] == '.' &&
        component[1] == '.')
    {
        if (*length > 1)
        {
            while (*length > 1 &&
                   output[*length - 1] != '/')
            {
                --(*length);
            }

            if (*length > 1)
                --(*length);

            output[*length] = 0;
        }

        return true;
    }

    const uint32_t separator =
        (*length > 1) ? 1 : 0;

    if (*length + separator + component_length > 255)
        return false;

    if (separator)
        output[(*length)++] = '/';

    for (uint32_t i = 0; i < component_length; ++i)
        output[(*length)++] = component[i];

    output[*length] = 0;

    return true;
}

static bool append_path_components(
    char* output,
    uint32_t* length,
    const char* path
)
{
    if (!path)
        return false;

    uint32_t i = 0;

    while (path[i])
    {
        while (path[i] == '/')
            ++i;

        if (!path[i])
            break;

        char component[256];
        uint32_t component_length = 0;

        while (path[i] && path[i] != '/')
        {
            if (component_length >= 255)
                return false;

            component[component_length++] = path[i++];
        }

        component[component_length] = 0;

        if (!append_path_component(
                output,
                length,
                component,
                component_length))
        {
            return false;
        }
    }

    return true;
}

static bool normalize_shell_path(
    const char* path,
    char* output
)
{
    if (!path || !*path || !output)
        return false;

    output[0] = '/';
    output[1] = 0;

    uint32_t length = 1;

    if (path[0] != '/')
    {
        if (!append_path_components(
                output,
                &length,
                ATL2S::A2FS::current_path()))
        {
            return false;
        }
    }

    return append_path_components(
        output,
        &length,
        path
    );
}

/*
 * Protect:
 *
 * - The root directory.
 * - The current working directory.
 * - Any ancestor of the current working directory.
 *
 * This prevents the shell from deleting the directory
 * it is currently using.
 */
static bool protects_current_directory(const char* path)
{
    char target[256];

    if (!normalize_shell_path(path, target))
        return true;

    const char* current =
        ATL2S::A2FS::current_path();

    if (shell_equal(target, "/"))
        return true;

    uint32_t target_length = shell_length(target);

    if (shell_equal(target, current))
        return true;

    if (shell_starts_with(current, target) &&
        current[target_length] == '/')
    {
        return true;
    }

    return false;
}

/* =========================================================
   RECURSIVE DIRECTORY DELETION
   ========================================================= */

/*
 * A2FS::list() produces:
 *
 *   filename\n
 *   subdirectory/\n
 *
 * Directories have a trailing slash.
 *
 * We remove one entry, then list the directory again.
 * This avoids relying on a stale listing after modification.
 */

static bool remove_directory_tree_at_depth(unsigned depth)
{
    if (depth >= 127)
    {
        console_write("Error: Directory nesting limit reached.\n");
        return false;
    }

    char* current_path = delete_paths[depth];

    for (;;)
    {
        uint64_t bytes_written = 0;

        ATL2S::A2FS::Status status =
            ATL2S::A2FS::list(
                current_path,
                file_buffer,
                sizeof(file_buffer),
                &bytes_written
            );

        if (status != ATL2S::A2FS::Status::OK)
        {
            print_status(status);
            return false;
        }

        if (bytes_written == 0)
            break;

        /*
         * Find the first newline-delimited entry.
         */
        uint32_t name_length = 0;

        while (name_length < bytes_written &&
               file_buffer[name_length] != '\n')
        {
            ++name_length;
        }

        /*
         * A2FS list() always terminates each entry with
         * a newline. Reject malformed output rather than
         * attempting to delete an uncertain path.
         */
        if (name_length == 0 ||
            name_length >= 256 ||
            name_length >= bytes_written)
        {
            console_write("Error: Invalid directory listing.\n");
            return false;
        }

        bool is_directory =
            file_buffer[name_length - 1] == '/';

        if (is_directory)
            --name_length;

        if (name_length == 0 ||
            (name_length == 1 &&
             file_buffer[0] == '.') ||
            (name_length == 2 &&
             file_buffer[0] == '.' &&
             file_buffer[1] == '.'))
        {
            console_write("Error: Unsafe directory entry.\n");
            return false;
        }

        /*
         * Build the full child path in the next static
         * recursion slot.
         */
        char* child_path = delete_paths[depth + 1];

        uint32_t parent_length =
            shell_length(current_path);

        uint32_t separator =
            parent_length > 1 &&
            current_path[parent_length - 1] != '/';

        if (parent_length + separator + name_length > 255)
        {
            console_write("Error: Child path is too long.\n");
            return false;
        }

        for (uint32_t i = 0; i < parent_length; ++i)
            child_path[i] = current_path[i];

        uint32_t child_length = parent_length;

        if (separator)
            child_path[child_length++] = '/';

        for (uint32_t i = 0; i < name_length; ++i)
            child_path[child_length++] = file_buffer[i];

        child_path[child_length] = 0;

        if (is_directory)
        {
            if (!remove_directory_tree_at_depth(depth + 1))
                return false;
        }
        else
        {
            status = ATL2S::A2FS::rmfil(child_path);

            if (status != ATL2S::A2FS::Status::OK)
            {
                console_write("Could not remove file: ");
                console_write(child_path);
                console_put('\n');

                print_status(status);
                return false;
            }
        }
    }

    /*
     * All children are gone. Remove this directory itself.
     */
    ATL2S::A2FS::Status status =
        ATL2S::A2FS::rmdir(current_path);

    if (status != ATL2S::A2FS::Status::OK)
    {
        console_write("Could not remove directory: ");
        console_write(current_path);
        console_put('\n');

        print_status(status);
        return false;
    }

    return true;
}

static bool remove_directory_tree(const char* path)
{
    if (!path || !*path)
        return false;

    if (protects_current_directory(path))
    {
        console_write(
            "Refusing to delete the root directory, "
            "current directory, or one of its ancestors.\n"
        );

        return false;
    }

    uint32_t length = shell_length(path);

    if (length > 255)
    {
        console_write("Error: Path is too long.\n");
        return false;
    }

    shell_copy(delete_paths[0], path);

    return remove_directory_tree_at_depth(0);
}

/*
 * Ask for explicit confirmation.
 *
 * Only y/Y confirms deletion.
 * The remainder of the input line is consumed so that
 * it cannot accidentally become the next shell command.
 */
static bool confirm_recursive_delete(const char* path)
{
    if (executing_from_gui_terminal)
    {
        console_write("Interactive confirmation is unavailable in A-Shell. Run this command in the native terminal.\n");
        return false;
    }

    console_write("Directory is not empty.\n");
    console_write("Delete all contents of '");
    console_write(path);
    console_write("' recursively? [y/N] ");

    char response = keyboard_getchar();

    console_put(response);

    bool confirmed =
        response == 'y' || response == 'Y';

    /*
     * Consume the rest of the confirmation line.
     */
    while (response != '\n' && response != '\r')
    {
        response = keyboard_getchar();
    }

    console_put('\n');

    return confirmed;
}

static void execute_rmdir(const char* path)
{
    if (!path || !*path)
    {
        console_write("Usage: rmdir PATH\n");
        return;
    }

    if (!ATL2S::A2FS::is_mounted())
    {
        console_write("A2FS is not mounted.\n");
        return;
    }

    /*
     * Check before even attempting the normal rmdir.
     * This also catches paths such as /foo/../.
     */
    if (protects_current_directory(path))
    {
        console_write(
            "Refusing to remove the root directory, "
            "current directory, or one of its ancestors.\n"
        );

        return;
    }

    /*
     * First try normal rmdir.
     * Empty directories are deleted immediately.
     */
    ATL2S::A2FS::Status status =
        ATL2S::A2FS::rmdir(path);

    if (status == ATL2S::A2FS::Status::OK)
    {
        console_write("Directory removed.\n");
        return;
    }

    /*
     * Only DIRECTORY_NOT_EMPTY triggers the recursive
     * confirmation flow. Other errors remain errors.
     */
    if (status != ATL2S::A2FS::Status::DIRECTORY_NOT_EMPTY)
    {
        print_status(status);
        return;
    }

    if (!confirm_recursive_delete(path))
    {
        console_write("Deletion cancelled.\n");
        return;
    }

    if (remove_directory_tree(path))
    {
        console_write("Directory and all contents removed.\n");
    }
    else
    {
        console_write("Directory removal was incomplete.\n");
    }
}

/* =========================================================
   A2EX VALIDATION
   ========================================================= */

static bool validate_elf64(
    const uint8_t* elf,
    uint64_t size
)
{
    if (!elf || size < 64)
        return false;

    if (elf[0] != 0x7F ||
        elf[1] != 'E' ||
        elf[2] != 'L' ||
        elf[3] != 'F' ||
        elf[4] != 2 ||
        elf[5] != 1 ||
        elf[6] != 1)
    {
        return false;
    }

    if (read16(elf + 16) != 2 ||
        read16(elf + 18) != 62)
    {
        return false;
    }

    const uint64_t phoff = read64(elf + 32);
    const uint16_t ehsize = read16(elf + 52);
    const uint16_t phentsize = read16(elf + 54);
    const uint16_t phnum = read16(elf + 56);

    if (ehsize < 64 ||
        phentsize < 56 ||
        phnum == 0)
    {
        return false;
    }

    if (phoff > size ||
        static_cast<uint64_t>(phnum) >
            (size - phoff) / phentsize)
    {
        return false;
    }

    for (uint16_t i = 0; i < phnum; ++i)
    {
        const uint8_t* ph =
            elf + phoff +
            static_cast<uint64_t>(i) * phentsize;

        const uint32_t type = read32(ph);

        /*
         * Dynamic linking and interpreters are unsupported.
         */
        if (type == 2 || type == 3)
            return false;
    }

    return true;
}

static bool validate_a2ex(
    const uint8_t* data,
    uint64_t size,
    uint64_t* payload_offset,
    uint64_t* payload_size
)
{
    if (!data || size < sizeof(A2EXHeader))
    {
        console_write("[A2EX] File is too small.\n");
        return false;
    }

    A2EXHeader header{};

    for (uint64_t i = 0; i < sizeof(header); ++i)
    {
        reinterpret_cast<uint8_t*>(&header)[i] = data[i];
    }

    if (header.magic[0] != 'A' ||
        header.magic[1] != '2' ||
        header.magic[2] != 'E' ||
        header.magic[3] != 'X')
    {
        console_write("[A2EX] Invalid magic.\n");
        return false;
    }

    if (header.major_version != 1 ||
        header.minor_version > 0 ||
        header.header_size != 64 ||
        header.architecture != 2 ||
        header.abi_version != 1 ||
        header.flags != 0)
    {
        console_write("[A2EX] Unsupported format or architecture.\n");
        return false;
    }

    if (header.payload_offset != 64 ||
        header.payload_offset > size ||
        header.payload_size != size - header.payload_offset)
    {
        console_write("[A2EX] Invalid payload bounds.\n");
        return false;
    }

    const uint32_t expected_header_crc =
        header.header_crc32c;

    header.header_crc32c = 0;

    if (crc32c(&header, sizeof(header)) != expected_header_crc)
    {
        console_write("[A2EX] Header checksum mismatch.\n");
        return false;
    }

    const uint8_t* payload =
        data + header.payload_offset;

    if (crc32c(payload, header.payload_size) !=
        header.payload_crc32c)
    {
        console_write("[A2EX] Payload checksum mismatch.\n");
        return false;
    }

    if (!validate_elf64(payload, header.payload_size))
    {
        console_write("[A2EX] Invalid or unsupported ELF executable.\n");
        return false;
    }

    *payload_offset = header.payload_offset;
    *payload_size = header.payload_size;

    return true;
}

/* =========================================================
   A2EX PROGRAM EXECUTION
   ========================================================= */

/*
 * Returns false only when:
 *
 * - quiet_missing is enabled, and
 * - the requested application does not exist.
 *
 * This allows generic app resolution without printing
 * filesystem errors for every unknown command.
 */
static bool execute_program(
    const char* filename,
    bool quiet_missing = false
)
{
    if (!ATL2S::A2FS::is_mounted())
    {
        console_write("A2FS is not mounted.\n");
        return true;
    }

    if (!filename || !*filename)
    {
        console_write("Usage: ./program.a2ex\n");
        return true;
    }

    uint64_t bytes_read = 0;

    const ATL2S::A2FS::Status status =
        ATL2S::A2FS::read(
            filename,
            program_buffer,
            sizeof(program_buffer),
            &bytes_read
        );

    if (status != ATL2S::A2FS::Status::OK)
    {
        if (quiet_missing &&
            status == ATL2S::A2FS::Status::FILE_NOT_FOUND)
        {
            return false;
        }

        print_status(status);
        return true;
    }

    console_write("[A2EX] Loading ");
    console_write(filename);
    console_put('\n');

    uint64_t payload_offset = 0;
    uint64_t payload_size = 0;

    if (!validate_a2ex(
            program_buffer,
            bytes_read,
            &payload_offset,
            &payload_size))
    {
        console_write("[A2EX] Program rejected.\n");
        return true;
    }

    console_write("[A2EX] Validated.\n");

    const int64_t pid = ATL2S::Process::spawn_kernel_elf(
        program_buffer + payload_offset,
        payload_size,
        filename
    );

    if (pid < 0)
    {
        console_write("[A2EX] Could not create process. Error ");
        print_number(static_cast<uint64_t>(-pid));
        console_write(".\n");
        return true;
    }

    console_write("[A2EX] Started process PID ");
    print_number(static_cast<uint64_t>(pid));
    console_write(".\n");
    return true;
}

/* =========================================================
   GENERIC APPLICATION RESOLVER
   ========================================================= */

/*
 * Application naming convention:
 *
 *   /src/APPNAME/APPNAME.a2ex
 *
 * Examples:
 *
 *   a2cc        -> /src/a2cc/a2cc.a2ex
 *   editor      -> /src/editor/editor.a2ex
 *   filemanager -> /src/filemanager/filemanager.a2ex
 *
 * No application names are hardcoded.
 */

static bool valid_app_name(const char* name)
{
    if (!name || !*name)
        return false;

    uint32_t length = 0;

    while (name[length])
    {
        const char c = name[length];

        const bool valid =
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '_' ||
            c == '-';

        if (!valid)
            return false;

        ++length;

        if (length > 50)
            return false;
    }

    return true;
}

static bool build_app_path(
    const char* app_name,
    char* output,
    uint64_t output_capacity
)
{
    if (!valid_app_name(app_name) ||
        !output ||
        output_capacity == 0)
    {
        return false;
    }

    const char prefix[] = "/src/";
    const char suffix[] = ".a2ex";

    uint64_t name_length = 0;

    while (app_name[name_length])
        ++name_length;

    const uint64_t required =
        sizeof(prefix) - 1 +
        name_length +
        1 +
        name_length +
        sizeof(suffix);

    if (required > output_capacity)
        return false;

    uint64_t position = 0;

    for (uint64_t i = 0; i < sizeof(prefix) - 1; ++i)
        output[position++] = prefix[i];

    for (uint64_t i = 0; i < name_length; ++i)
        output[position++] = app_name[i];

    output[position++] = '/';

    for (uint64_t i = 0; i < name_length; ++i)
        output[position++] = app_name[i];

    for (uint64_t i = 0; i < sizeof(suffix) - 1; ++i)
        output[position++] = suffix[i];

    output[position] = 0;

    return true;
}

static bool execute_named_app(const char* app_name)
{
    if (!valid_app_name(app_name))
        return false;

    if (!ATL2S::A2FS::is_mounted())
    {
        console_write("A2FS is not mounted.\n");
        return true;
    }

    char app_path[128];

    if (!build_app_path(
            app_name,
            app_path,
            sizeof(app_path)))
    {
        return false;
    }

    return execute_program(app_path, true);
}

/* =========================================================
   COMMAND DISPATCH
   ========================================================= */

static void shell_execute(
    char* command,
    const char* about,
    const char* version,
    ShellCallback halt,
    ShellCallback reboot
)
{
    if (shell_equal(command, "help"))
    {
        console_write(
            "ATL2S commands:\n"
            "\n"
            "  help                    Show commands\n"
            "  about                   About this edition\n"
            "  version                 Version information\n"
            "  clear                   Clear the screen\n"
            "  echo TEXT               Print text\n"
            "\n"
            "  a2fs                    Filesystem status\n"
            "  a2fs mount              Mount A2FS\n"
            "  a2fs unmount            Unmount A2FS\n"
            "\n"
            "  ls [PATH]               List directory contents\n"
            "  pwd                     Show current directory\n"
            "  mkdir PATH              Create a directory\n"
            "  rmdir PATH              Remove a directory\n"
            "  rmfil PATH              Delete a file\n"
            "  cd PATH                 Change directory\n"
            "\n"
            "  read PATH               Read a file\n"
            "  write PATH TEXT         Create or overwrite a file\n"
            "  cpy SOURCE DESTINATION  Copy a file\n"
            "\n"
            "  ./PROGRAM.a2ex          Execute an A2EX program by path\n"
            "  APPNAME                 Run /src/APPNAME/APPNAME.a2ex\n"
            "  ps                      List running processes\n"
            "  kill PID                Terminate another process\n"
            "\n"
            "  halt                    Halt the system\n"
            "  reboot                  Reboot the system\n"
            "\n"
            "Non-empty directories require recursive-delete confirmation.\n"
        );
    }
    else if (shell_equal(command, "about"))
    {
        console_write(about);
        console_put('\n');
    }
    else if (shell_equal(command, "version"))
    {
        console_write(version);
        console_put('\n');
    }
    else if (shell_equal(command, "clear"))
    {
        console_clear();
    }
    else if (shell_equal(command, "pwd"))
    {
        if (!ATL2S::A2FS::is_mounted())
        {
            console_write("A2FS is not mounted.\n");
        }
        else
        {
            console_write(ATL2S::A2FS::current_path());
            console_put('\n');
        }
    }
    else if (shell_equal(command, "ls"))
    {
        execute_ls(".");
    }
    else if (shell_starts_with(command, "ls "))
    {
        execute_ls(command + 3);
    }
    else if (shell_equal(command, "a2fs"))
    {
        execute_a2fs(const_cast<char*>(""));
    }
    else if (shell_starts_with(command, "a2fs "))
    {
        execute_a2fs(command + 5);
    }
    else if (shell_starts_with(command, "read "))
    {
        execute_read(command + 5);
    }
    else if (shell_starts_with(command, "cpy "))
    {
        execute_copy(command + 4);
    }
    else if (shell_starts_with(command, "write "))
    {
        execute_write(command + 6);
    }
    else if (shell_starts_with(command, "mkdir "))
    {
        execute_path_command(
            "mkdir",
            command + 6,
            ATL2S::A2FS::mkdir
        );
    }
    else if (shell_starts_with(command, "rmdir "))
    {
        execute_rmdir(command + 6);
    }
    else if (shell_starts_with(command, "rmfil "))
    {
        execute_path_command(
            "rmfil",
            command + 6,
            ATL2S::A2FS::rmfil
        );
    }
    else if (shell_starts_with(command, "cd "))
    {
        execute_path_command(
            "cd",
            command + 3,
            ATL2S::A2FS::chdir
        );
    }
    else if (shell_equal(command, "cd"))
    {
        print_status(ATL2S::A2FS::chdir("/"));
    }
    else if (shell_starts_with(command, "./"))
    {
        if (!execute_program(command + 2, false))
        {
            print_status(
                ATL2S::A2FS::Status::FILE_NOT_FOUND
            );
        }
    }
    else if (shell_equal(command, "ps"))
    {
        execute_process_list();
    }
    else if (shell_starts_with(command, "kill "))
    {
        execute_process_kill(command + 5);
    }
    else if (shell_equal(command, "halt"))
    {
        if (halt)
            halt();
    }
    else if (shell_equal(command, "reboot"))
    {
        if (reboot)
            reboot();
    }
    else if (shell_starts_with(command, "echo "))
    {
        console_write(command + 5);
        console_put('\n');
    }
    else if (command[0])
    {
        if (!execute_named_app(command))
        {
            console_write("Unknown command: ");
            console_write(command);
            console_put('\n');
        }
    }
}

uint64_t shell_execute_from_app(const char* input, char* output, uint64_t capacity)
{
    if (!input || !output || capacity < 2) return static_cast<uint64_t>(-22);

    char command[256];
    uint64_t length = 0;
    while (input[length] && length < sizeof(command) - 1)
    {
        command[length] = input[length];
        ++length;
    }
    if (input[length]) return static_cast<uint64_t>(-7);
    command[length] = 0;

    console_capture_begin(output, static_cast<uint32_t>(
        capacity > 0xFFFFFFFFULL ? 0xFFFFFFFFu : capacity));
    executing_from_gui_terminal = true;
    shell_execute(command, active_about, active_version,
                  active_halt, active_reboot);
    executing_from_gui_terminal = false;
    return console_capture_end();
}

/* =========================================================
   SHELL MAIN LOOP
   ========================================================= */

void shell_run(
    const char* edition,
    const char* about,
    const char* version,
    ShellCallback halt,
    ShellCallback reboot
)
{
    active_about = about ? about : "ATL2S";
    active_version = version ? version : "0.2.0-dev";
    active_halt = halt;
    active_reboot = reboot;

    console_write("ATL2S ");
    console_write(edition);
    console_write(" command shell\n");

    console_write("Type 'help' for commands.\n\n");

    shell_prompt(edition);

    unsigned int length = 0;

    for (;;)
    {
        char c = keyboard_getchar();

        if (c == '\n' || c == '\r')
        {
            console_put('\n');

            line[length] = 0;

            // A2FS and shell command handlers currently use shared kernel
            // state. Keep the kernel command transaction atomic while user
            // processes are preemptively scheduled between commands.
            __asm__ __volatile__("cli" ::: "memory");
            shell_execute(
                line,
                about,
                version,
                halt,
                reboot
            );

            length = 0;
            shell_prompt(edition);
            __asm__ __volatile__("sti" ::: "memory");
        }
        else if (c == '\b')
        {
            if (length > 0)
            {
                --length;
                line[length] = 0;
                console_put('\b');
            }
        }
        else if (c >= 32 && c < 127)
        {
            if (length < sizeof(line) - 1)
            {
                line[length++] = c;
                line[length] = 0;
                console_put(c);
            }
        }
    }
}
