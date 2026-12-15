#ifndef ATL2S_SHELL_COPY_HPP
#define ATL2S_SHELL_COPY_HPP

#include <stdint.h>
#include "../../kernel/drivers/storage/a2fs.hpp"

namespace ATL2S::Shell
{
inline A2FS::Status copy_file(
    const char* source,
    const char* destination,
    void* buffer,
    uint64_t capacity,
    uint64_t* bytes_copied
)
{
    if (bytes_copied)
        *bytes_copied = 0;

    if (!source || !*source || !destination || !*destination ||
        !buffer || !capacity || !bytes_copied)
        return A2FS::Status::INVALID_ARGUMENT;

    uint64_t bytes_read = 0;
    A2FS::Status status = A2FS::read(
        source,
        buffer,
        capacity,
        &bytes_read
    );

    if (status != A2FS::Status::OK)
        return status;

    status = A2FS::write(
        destination,
        buffer,
        bytes_read
    );

    if (status == A2FS::Status::OK)
        *bytes_copied = bytes_read;

    return status;
}
}

#endif
