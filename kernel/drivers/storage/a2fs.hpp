
#ifndef ATL2S_A2FS_HPP
#define ATL2S_A2FS_HPP

#include <stdint.h>
#include "block_device.hpp"

namespace ATL2S {
namespace A2FS {

enum class Status : uint8_t {
    OK = 0,
    NOT_MOUNTED,
    INVALID_ARGUMENT,
    IO_ERROR,
    INVALID_FILESYSTEM,
    UNSUPPORTED,
    NO_SPACE,
    FILE_NOT_FOUND,
    FILE_EXISTS,
    DIRECTORY_FULL,
    FILE_TOO_LARGE,
    CORRUPT,
    NOT_DIRECTORY,
    IS_DIRECTORY,
    DIRECTORY_NOT_EMPTY,
    PATH_TOO_LONG
};

Status mount(Storage::BlockDevice* device);
Status unmount();
bool is_mounted();

Status read(
    const char* filename,
    void* buffer,
    uint64_t capacity,
    uint64_t* bytes_read
);

Status write(
    const char* filename,
    const void* buffer,
    uint64_t length
);

Status mkdir(const char* path);
Status rmdir(const char* path);
Status rmfil(const char* path);
Status chdir(const char* path);

/* List directory contents into a text buffer. */
Status list(
    const char* path,
    char* buffer,
    uint64_t capacity,
    uint64_t* bytes_written
);

const char* current_path();
const char* status_string(Status status);

}
}

#endif
