# HYPER Storage and Shell

## Storage stack

The current HYPER storage path is built around ATA PIO and the native A2FS filesystem.

Conceptually, the layers are:

1. ATA PIO device access.
2. Block-device interface.
3. A2FS on-disk structures and filesystem driver.
4. Mount and path operations.
5. Shell file commands and userspace file syscalls.

A driver or interface existing in the tree does not imply broad device compatibility or complete error recovery.

## A2FS

A2FS is the native ATL2S filesystem format. The current 1.0 draft describes:

- 4096-byte blocks.
- 64-bit physical block addresses.
- Inode-based files and directories.
- Inline extents with an external extent-tree design for larger mappings.
- UTF-8, case-preserving names up to 255 bytes.
- CRC32C superblock checksums and a backup superblock.
- No journaling in version 1.0; journaling remains a possible later feature.

A2FS is still a prototype. The specification, on-disk implementation, and kernel driver must be treated as evolving together.

FAT32 is a separate planned filesystem driver. It is not the A2FS format and should not be described as currently implemented.

## Shell commands

The current README documents these commands:

| Command | Purpose |
|---|---|
| `help` | List commands |
| `about`, `version` | Edition and version information |
| `clear` | Clear the console |
| `echo TEXT` | Print text |
| `pwd`, `ls [PATH]`, `cd PATH` | Navigate directories |
| `mkdir PATH`, `rmdir PATH` | Directory operations |
| `rmfil PATH` | Remove a file |
| `read PATH` | Read a file |
| `write PATH TEXT` | Create or overwrite a file |
| `cpy SOURCE DESTINATION` | Copy a file |
| `a2fs` | Show A2FS status |
| `a2fs mount` | Mount A2FS from the available ATA device |
| `a2fs unmount` | Unmount A2FS |
| `./PROGRAM.a2ex` | Attempt to launch an A2EX program |
| `halt` | Halt the system |
| `reboot` | Request a reboot |

The reboot command is currently a placeholder: hardware reboot is not implemented in HYPER yet. Filesystem commands require a usable mounted A2FS volume.

## Host-side image preparation

The separate [Shared Tools repository](https://github.com/painispainyeah/ATL2S-Shared-Tools) contains the A2FS host utility and A2EX packer.

The host utility edits image files offline. It is not the kernel driver. Back up images before mutating them, and do not edit an image while HYPER or another process is using it.

## Testing checklist

- Verify that the expected ATA device is detected.
- Confirm that the intended A2FS image is attached to the expected virtual IDE device.
- Check that the volume mounts before relying on shell file commands.
- Test file creation, readback, replacement, and removal on disposable images.
- Test A2EX package validation separately from actual application execution.
