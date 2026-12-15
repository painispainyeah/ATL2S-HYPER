# ATL2S HYPER Wiki

**ATL2S HYPER** is the x86-64, UEFI edition of the ATL2S operating-system family. It boots directly through UEFI, loads its own freestanding kernel, and provides an early shell, A2FS storage path, and experimental Ring 3 application execution.

> **Status:** 0.2.0-dev. Experimental development system, not production-ready.

## Start here

- [Architecture and boot sequence](Architecture.md)
- [Kernel and userspace](Kernel-and-Userspace.md)
- [Storage, A2FS, and shell](Storage-and-Shell.md)
- [Build, test, and development](Development.md)

## Edition boundaries

| Edition | CPU | Firmware | Kernel |
|---|---|---|---|
| [HYPER](https://github.com/painispainyeah/ATL2S-HYPER) | x86-64 | UEFI | 64-bit |
| [SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE) | i386 | Legacy BIOS | 32-bit |

The editions share ATL2S formats and design conventions, including A2BP and A2FS. Their bootloaders and architecture-specific kernel code are separate.

## Repository map

- `bootloader/`: UEFI application and handoff assembly.
- `kernel/arch/x86_64/`: CPU tables, interrupt handling, Ring 3, and syscall entry.
- `kernel/core/`: kernel entry and console logic.
- `kernel/drivers/storage/`: block-device, ATA PIO, and A2FS kernel path.
- `formats/A2FS/`: on-disk implementation and host-side formatter/inspection tools.
- `system/shell/`: command interpreter, file operations, and A2EX launch path.
- `documentation/`: format specifications and subsystem notes.

## Related documentation

- [A2BP boot protocol](../documentation/A2BP-BOOT-PROTOCOL.md)
- [A2FS 1.0 draft](../documentation/A2FS-1.0.md)
- [A2EX 1.0](../documentation/A2EX-1.0.md)
- [Shared Tools and HYPER SDK](https://github.com/painispainyeah/ATL2S-Shared-Tools/tree/main/documentation)

The wiki describes the implementation and current design intent. For exact behavior, the source at the revision being built remains authoritative.
