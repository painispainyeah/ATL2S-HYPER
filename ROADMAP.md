# ATL2S HYPER Roadmap

This document tracks intended development work for the x86-64 UEFI edition of ATL2S.

It separates **planned features** from **known defects**. An item being listed here does not mean the current implementation is broken. Completion should be recorded only after the feature is implemented and tested.

## Status legend

- [x] Implemented: present in the repository's current documented implementation.
- [ ] Planned: intended work that is not yet complete.
- [ ] In progress: use this only when implementation has actually started.
- **Validation needed:** implementation exists, but its behaviour still needs broader or repeatable testing.

## 1. Boot and kernel foundation

- [x] UEFI application bootloader (BOOTX64.EFI).
- [x] Kernel loading and A2BP boot-information handoff.
- [x] GOP framebuffer handoff.
- [x] GDT, TSS, IDT, and x86-64 kernel entry infrastructure.
- [ ] Harden boot-time validation and error reporting.
- [ ] Improve memory-map handling and physical memory management.
- [ ] Add repeatable boot tests covering missing, malformed, and incompatible boot assets.
- [ ] Validate boot on physical UEFI hardware in addition to QEMU/OVMF.

## 2. Memory and execution

- [x] Initial Ring 3 execution path.
- [x] Syscall entry through interrupt vector 0x80.
- [x] Initial A2EX loader for supported static ELF64 programs.
- [ ] Expand the user address-space layout and remove current fixed-size limitations.
- [ ] Add a kernel heap and a userspace allocation interface.
- [ ] Add virtual-memory management and page-level user/kernel isolation.
- [ ] Add process creation, termination, and scheduling.
- [ ] Define a stable userspace ABI before expanding application compatibility.

## 3. A2EX and application environment

- [x] Experimental A2EX package format and validation path.
- [x] Static ELF64 payload support for the current HYPER target.
- [ ] Validate packer, inspector, and kernel loader against shared test fixtures.
- [ ] Improve loader diagnostics and malformed-input handling.
- [ ] Define argument passing and environment conventions.
- [ ] Add dynamic linking only after the memory and ABI foundations are ready.
- [ ] Grow the native application and utility collection.

## 4. A2FS and storage

- [x] ATA PIO block-device support.
- [x] A2FS host-side tools and an initial kernel mount/driver path.
- [ ] Complete and harden A2FS kernel operations.
- [ ] Improve consistency checks, error handling, and recovery behaviour.
- [ ] Add comprehensive filesystem tests for creation, reading, writing, deletion, and directory operations.
- [ ] Validate behaviour across remounts and interrupted operations.
- [ ] Add FAT32 as a separate filesystem driver. FAT32 is not part of the A2FS format.

A2FS 1.0 currently has no journaling. Journaling is a possible later feature, not a prerequisite silently assumed by this roadmap.

## 5. Hardware and system services

- [x] Framebuffer console.
- [x] PS/2 keyboard input.
- [x] ATA PIO storage path.
- [ ] Improve driver interfaces and device discovery.
- [ ] Add broader storage-controller support.
- [ ] Add USB input and storage support.
- [ ] Add networking support.
- [ ] Improve interrupt, timer, and power-management services.

## 6. Shell and user experience

- [x] Interactive command shell.
- [x] Basic directory and file commands backed by the current storage path.
- [x] A2EX program launch command.
- [ ] Improve command parsing, quoting, and error messages.
- [ ] Add shell scripting and command composition.
- [ ] Add system information and diagnostic utilities.

## 7. Build, testing, and release quality

- [x] Make-based Linux build.
- [x] QEMU/OVMF launch workflow.
- [ ] Make clean builds reproducible across documented Linux environments.
- [ ] Add automated format, loader, and filesystem test suites.
- [ ] Add a repeatable QEMU smoke-test workflow.
- [ ] Document known hardware compatibility and release limitations.
- [ ] Establish versioned development milestones and release criteria.

## Scope notes

- HYPER targets x86-64 PCs booting through UEFI.
- SQUARE has its own separate roadmap and BIOS/i386 implementation.
- This roadmap describes intended work, not a claim that every listed item is a current bug.
