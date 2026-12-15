# HYPER shell and storage guide

This page describes the current HYPER command interpreter in `system/shell/` and its interaction with the storage subsystem.

## Shell model

The shell is part of the kernel image. It is not a separate user process. It reads keyboard input, parses a command line, and calls kernel-side console, storage, and execution routines.

The current command buffer is fixed-size (256 bytes). File operations use fixed-size buffers in the shell, including a 4096-byte file buffer. These limits are implementation details and should be considered when testing long input or large files.

## Commands

The commands currently documented by the HYPER README include:

| Command | Purpose |
|---|---|
| `help` | Print command help |
| `about` | Show edition information |
| `version` | Show version information |
| `clear` | Clear the console |
| `echo TEXT` | Print text |
| `pwd` | Show current directory |
| `ls [PATH]` | List a directory |
| `cd PATH` | Change directory |
| `mkdir PATH` | Create a directory |
| `rmdir PATH` | Remove a directory |
| `rmfil PATH` | Remove a file |
| `read PATH` | Read a file |
| `write PATH TEXT` | Create or overwrite a file |
| `cpy SOURCE DESTINATION` | Copy a file |
| `a2fs` | Show A2FS status |
| `a2fs mount` | Attempt to mount the available ATA-backed A2FS volume |
| `a2fs unmount` | Unmount A2FS |
| `./PROGRAM.a2ex` | Load and run an A2EX application |
| `halt` | Halt the CPU |
| `reboot` | Current placeholder; hardware reboot is not implemented |

The exact accepted syntax is defined by the current shell parser. The help output compiled into the current revision should be treated as authoritative if it differs from this table.

## Storage layers

The current source separates storage into:

1. A block-device interface.
2. ATA PIO support and device initialization.
3. The A2FS kernel driver.
4. Shell commands that call the filesystem interface.

This is an early storage stack. The presence of a mount command does not imply support for every ATA controller, partition scheme, or A2FS feature.

## A2FS operations

Filesystem commands require a successfully mounted A2FS volume. Paths are interpreted by the A2FS implementation, not by a host operating system.

A2FS uses 4096-byte blocks and an inode/extent design in the current 1.0 draft. The draft has no journaling in version 1.0; this is a version-specific decision, not a permanent ban on future journaling.

See [A2FS 1.0](A2FS-1.0.md) for the on-disk layout and open design items. For offline image editing from the host, use the separate [Shared Tools A2FS utility](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/A2FS-HOST-TOOLS.md).

## A2EX execution

HYPER's initial application path accepts an A2EX package containing a supported static ELF64 payload. The shell validates package metadata/checksums and invokes the x86-64 userspace loader.

The current syscall interface and example application workflow are documented in the [HYPER SDK guide](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/HYPER-SDK.md).

## Development cautions

- Back up disk images before host-side or kernel-side write tests.
- Do not assume a command is transactional or crash-safe.
- Avoid testing mutating filesystem operations on the only copy of an image.
- Keep shell buffer limits in mind.
- Treat the filesystem driver and userspace ABI as experimental.
