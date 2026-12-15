# HYPER documentation

This documentation describes the current **ATL2S HYPER** implementation: x86-64, UEFI, GOP framebuffer handoff, and the initial Ring 3 environment.

## Guides and specifications

- [Architecture overview](ARCHITECTURE.md): boot-to-kernel path, subsystem map, userspace boundary, and storage layers.
- [UEFI bootloader](BOOTLOADER.md): kernel loading, ELF constraints, A2BP handoff, and firmware exit.
- [Shell and storage](SHELL-AND-STORAGE.md): command reference, A2FS integration, and A2EX execution.
- [A2BP 1.0](A2BP-BOOT-PROTOCOL.md): packed boot-information structure shared with SQUARE.
- [A2FS 1.0](A2FS-1.0.md): current on-disk format draft and unresolved design details.
- [A2EX 1.0](A2EX-1.0.md): HYPER executable package and supported ELF64 payload.

## Userspace and host tools

The separately maintained [ATL2S Shared Tools repository](https://github.com/painispainyeah/ATL2S-Shared-Tools) contains the host-side A2EX packer/inspector, A2FS image utility, and HYPER SDK examples.

- [HYPER SDK and syscall guide](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/HYPER-SDK.md)
- [A2EX host tools](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/A2EX.md)
- [A2FS host utility](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/A2FS-HOST-TOOLS.md)

## Status and scope

These pages document the code currently present, not a finalized operating-system ABI. HYPER is experimental. Build and runtime behavior may change; verify details against the source revision being used.

For the 32-bit BIOS edition, see [ATL2S SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE) and its separate documentation.
