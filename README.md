# ATL2S HYPER

**A standalone x86-64 operating system built from the ground up.**

ATL2S HYPER is the modern PC edition of the ATL2S operating system family. It is designed around a native 64-bit architecture, a custom kernel, independent system components, and the ATL2S ecosystem of executable and filesystem formats.

HYPER is built for modern x86-64 computers and boots through UEFI. It is developed as a bare-metal operating system rather than a Linux distribution or application.

> **Development status:** Experimental / 0.2.0-dev  
> This project is actively under development. Not all planned subsystems are complete or ready for everyday use.

---

## Overview

ATL2S HYPER is built around several independent components:

- **HYPER Kernel** – The core of the operating system.
- **UEFI Bootloader** – Loads the kernel and transfers control to it.
- **A2BP** – The ATL2S boot information and handoff protocol.
- **A2FS** – The native ATL2S filesystem.
- **A2EX** – The planned ATL2S executable format.
- **ATL2S Shell** – The command-line interface.
- **x86-64 Architecture Layer** – Handles processor initialization, interrupts, privilege levels, and system calls.

The long-term goal is to create an independent operating system with its own filesystem, executable ecosystem, drivers, and userspace environment.

## Current Features

### Bootloader

- Native x86-64 UEFI boot support.
- EFI application (`BOOTX64.EFI`).
- Kernel loading and handoff.
- UEFI Graphics Output Protocol integration.
- Memory map handoff.
- Custom A2BP boot information structure.

### Kernel

- Freestanding C++ kernel.
- x86-64 architecture initialization.
- Global Descriptor Table (GDT).
- Interrupt Descriptor Table (IDT).
- Task State Segment (TSS).
- Interrupt and exception handling infrastructure.
- Ring 3 userspace execution infrastructure.
- System call interface.

### Hardware

- PS/2 keyboard input.
- ATA PIO storage interface.
- Basic console and framebuffer output.
- QEMU virtual machine support.

### Command Shell

The current shell exposes commands for system interaction and filesystem operations. Filesystem commands depend on successful filesystem initialization and mounting; several storage and filesystem features are still under development.

| Command | Description |
| --- | --- |
| `help` | Display available commands |
| `about` | Display system information |
| `version` | Display version information |
| `clear` | Clear the screen |
| `echo TEXT` | Print text |
| `ls PATH` | List directory contents |
| `pwd` | Display current directory |
| `cd PATH` | Change directory |
| `mkdir PATH` | Create a directory |
| `rmdir PATH` | Remove a directory |
| `rmfil PATH` | Delete a file |
| `read PATH` | Read a file |
| `write PATH TEXT` | Create or overwrite a file |
| `cpy SOURCE DESTINATION` | Copy a file |
| `a2fs` | Display filesystem status |
| `a2fs mount` | Request an A2FS mount |
| `a2fs unmount` | Request an A2FS unmount |
| `./PROGRAM.a2ex` | Attempt to launch an A2EX program (experimental) |
| `halt` | Halt the system |
| `reboot` | Request a system reboot |

---

## ATL2S Formats

### A2BP – ATL2S Boot Protocol

A2BP defines the information exchanged between an ATL2S bootloader and its kernel.

Version 1 uses a shared 72-byte `A2BootInfo` structure.

It provides information such as:

- Platform identification.
- Boot mode.
- Physical memory map.
- Framebuffer address and dimensions.
- Framebuffer format.

The protocol is designed to provide a consistent boot interface across ATL2S editions.

Specification: [`documentation/A2BP-BOOT-PROTOCOL.md`](documentation/A2BP-BOOT-PROTOCOL.md)

### A2FS – ATL2S File System

A2FS is the native filesystem format designed for the ATL2S family.

Its current format design includes:

- 4096-byte blocks.
- 64-bit physical block addresses.
- Inode-based file management.
- Hybrid extent allocation.
- UTF-8 filenames.
- CRC32C metadata protection.
- Primary and backup superblocks.
- Native directory structures.

A2FS 1.0 is currently a development draft. Journaling is not included in the initial format, although it remains a possible future feature.

FAT32 interoperability is planned through a separate filesystem driver and import/export functionality. A FAT32 kernel driver and the A2FS kernel block-device mount implementation are not yet complete.

Specification: [`formats/A2FS/A2FS-1.0-DRAFT.md`](formats/A2FS/A2FS-1.0-DRAFT.md)

### A2EX – ATL2S Executable Format

A2EX is the planned native executable format for ATL2S.

It is reserved for a future development milestone and is not yet implemented as a complete executable format or userspace program-loading pipeline. The current bootloader loads the kernel as an ELF64 image; that does not mean A2EX itself is ELF64-based or implemented.

---

## Repository Structure

```text
ATL2S-HYPER/
│
├── bootloader/
│   ├── bootx64.cpp
│   └── handoff.S
│
├── documentation/
│   └── A2BP-BOOT-PROTOCOL.md
│
├── drivers/
│   └── keyboard.cpp
│
├── formats/
│   ├── A2EX/
│   └── A2FS/
│       ├── core/
│       ├── include/
│       ├── tools/
│       └── A2FS-1.0-DRAFT.md
│
├── kernel/
│   ├── arch/
│   │   └── x86_64/
│   ├── core/
│   ├── drivers/
│   │   └── storage/
│   ├── include/
│   ├── entry.cpp
│   └── kernel_linker.ld
│
├── system/
│   └── shell/
│
├── Makefile
├── buildhyper.sh
└── runhyper.sh
```

---

## Building

ATL2S HYPER is currently developed and built in a Linux environment.

### Requirements

- GNU Make
- GNU C++ compiler
- x86-64 cross-target GNU toolchain
- GNU Binutils
- GNU-EFI development libraries
- Parted
- DOS filesystem utilities
- Mtools
- QEMU
- OVMF UEFI firmware

On Ubuntu or Debian-based distributions, install the required packages:

```bash
sudo apt update

sudo apt install \
    build-essential \
    g++-x86-64-linux-gnu \
    binutils-x86-64-linux-gnu \
    gnu-efi \
    mtools \
    dosfstools \
    parted \
    qemu-system-x86 \
    ovmf
```

### Compile

Clone the repository:

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git

cd ATL2S-HYPER
```

Build the operating system:

```bash
make clean
make -j"$(nproc)"
```

The build produces:

```text
build/
├── BOOTX64.EFI
└── HYPER.KRN
```

The A2FS host utilities are also built through the Makefile.

### Run in QEMU

The repository includes a launcher that prepares a virtual EFI system partition and starts QEMU with OVMF.

```bash
./runhyper.sh
```

The launcher also attaches an A2FS disk image when one is available.

**Note:** QEMU and OVMF must be installed and their firmware files must be available at the paths expected by the launcher.

---

## Development Philosophy

ATL2S is intended to be an independent operating system ecosystem.

Rather than relying permanently on existing operating system infrastructure, the project aims to develop its own:

- Kernel and architecture interfaces.
- Filesystem and storage infrastructure.
- Executable format and program loader.
- System utilities.
- Application environment.
- Shared interfaces between different ATL2S editions.

HYPER is the x86-64 implementation of that vision.

---

## Roadmap

Planned development areas include:

- [ ] Complete A2FS kernel integration.
- [ ] FAT32 filesystem driver.
- [ ] Complete A2EX executable toolchain.
- [ ] Expand userspace and system-call functionality.
- [ ] Improve memory management.
- [ ] Expand hardware and storage driver support.
- [ ] Develop native ATL2S system utilities.
- [ ] Expand the application ecosystem.
- [ ] Improve hardware compatibility beyond QEMU.

The roadmap is subject to change as development progresses.

---

## Project

**Project:** ATL2S HYPER  
**Architecture:** x86-64  
**Boot mode:** UEFI  
**Kernel language:** C++ / Assembly  
**Development version:** 0.2.0-dev

**Repository:** [https://github.com/painispainyeah/ATL2S-HYPER](https://github.com/painispainyeah/ATL2S-HYPER)

---

*ATL2S HYPER – A different foundation for computing.*
