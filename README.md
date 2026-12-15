# ATL2S HYPER

**The 64-bit, UEFI-based PC edition of the ATL2S operating-system family.**

ATL2S HYPER is a freestanding x86-64 operating system built around its own kernel, bootloader, storage stack, command shell, and ATL2S system formats. It is the modern-PC counterpart to [ATL2S SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE), which targets 32-bit i386 systems and legacy BIOS boot.

HYPER is not a Linux distribution or an application. It boots directly through UEFI and runs its own kernel.

> **Development status:** 0.2.0-dev  
> Experimental. Core boot, architecture, shell, storage, and userspace components are under active development. This is not a production-ready operating system.

## The ATL2S family

ATL2S has separate editions for different hardware targets:

| Edition | Target | CPU architecture | Boot environment |
| --- | --- | --- | --- |
| [SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE) | Classic / legacy PCs | 32-bit i386 | Legacy BIOS |
| [HYPER](https://github.com/painispainyeah/ATL2S-HYPER) | Modern PCs | 64-bit x86-64 | UEFI |

The editions share the ATL2S design and format family, including the A2BP boot handoff and A2FS filesystem format. Their bootloaders and architecture-specific kernel code are separate.

## Current implementation

### Boot and kernel

- Native x86-64 UEFI application bootloader: `BOOTX64.EFI`.
- Loads `HYPER.KRN` and passes boot information to the kernel.
- UEFI Graphics Output Protocol framebuffer handoff.
- UEFI memory-map handoff through A2BP.
- Freestanding C++ kernel with x86-64 assembly entry and support code.
- Global Descriptor Table (GDT), Task State Segment (TSS), and Interrupt Descriptor Table (IDT).
- Ring 3 userspace execution infrastructure and a syscall gate at interrupt vector `0x80`.

### Hardware and storage

- Framebuffer console.
- PS/2 keyboard input.
- ATA PIO block-device support.
- A2FS storage driver and mount interface.
- QEMU/OVMF virtual-machine boot support.

Hardware support is deliberately limited at this stage. The presence of a driver or interface does not imply broad physical-hardware compatibility.

### Shell

The interactive shell currently includes:

| Command | Purpose |
| --- | --- |
| `help` | List available commands |
| `about` | Show edition information |
| `version` | Show version information |
| `clear` | Clear the console |
| `echo TEXT` | Print text |
| `pwd` | Show the current directory |
| `ls [PATH]` | List directory contents |
| `cd PATH` | Change directory |
| `mkdir PATH` | Create a directory |
| `rmdir PATH` | Remove a directory |
| `rmfil PATH` | Remove a file |
| `read PATH` | Read a file |
| `write PATH TEXT` | Create or overwrite a file |
| `cpy SOURCE DESTINATION` | Copy a file |
| `a2fs` | Show A2FS status |
| `a2fs mount` | Mount A2FS from the available ATA block device |
| `a2fs unmount` | Unmount A2FS |
| `./PROGRAM.a2ex` | Load and run an A2EX program |
| `halt` | Halt the system |
| `reboot` | Request a reboot |

Filesystem commands require a usable A2FS volume to be mounted. The reboot command is currently a placeholder: hardware reboot is not implemented in HYPER yet.

### Userspace and A2EX

HYPER has an initial Ring 3 execution path and an A2EX program loader.

The current A2EX package is a **64-byte custom header followed by an ELF64 executable payload**. The loader validates the package header and CRC32C checksums, then loads a supported static ELF64 executable into the user address space. Dynamic linking and external interpreters are rejected.

This is an initial executable package design, not a finished general-purpose application ABI. The userspace memory layout and loader limits are still small and subject to change.

The A2EX notes are in [`documentation/A2EX-1.0.md`](documentation/A2EX-1.0.md).

## ATL2S formats
For subsystem-level implementation notes and format specifications, see the [HYPER documentation index](documentation/README.md).


### A2BP – ATL2S Boot Protocol

A2BP defines the handoff structure shared by the ATL2S bootloaders and kernels. Version 1 uses a packed 72-byte `A2BootInfo` structure containing platform and boot-mode identifiers, memory-map information, and framebuffer information.

HYPER supplies UEFI memory-map and GOP framebuffer information. SQUARE currently supplies VGA text framebuffer information and no memory map.

Specification: [`documentation/A2BP-BOOT-PROTOCOL.md`](documentation/A2BP-BOOT-PROTOCOL.md)

### A2FS – ATL2S File System

A2FS is the native filesystem format shared by the ATL2S editions. The current 1.0 draft specifies:

- 4096-byte blocks and 64-bit physical block addresses.
- Inode-based file and directory structures.
- Two inline extents per inode, with an external extent-tree design for additional extents.
- UTF-8, case-preserving names up to 255 bytes.
- CRC32C superblock checksums and a backup superblock.
- No journaling in version 1.0; journaling remains a possible later feature.

The repositories contain an A2FS formatter, inspection utility, on-disk implementation, and an in-progress kernel driver. The format and driver are still prototypes. FAT32 is a separate planned filesystem driver; it is not the A2FS on-disk format and is not currently implemented.

Specification: [`documentation/A2FS-1.0.md`](documentation/A2FS-1.0.md)

## Repository layout

The source tree is organized by subsystem:

```text
ATL2S-HYPER/
├── bootloader/
│   ├── bootx64.cpp
│   └── handoff.S
├── documentation/
│   ├── A2BP-BOOT-PROTOCOL.md
│   ├── A2EX-1.0.md
│   └── A2FS-1.0.md
├── drivers/
│   └── keyboard.cpp
├── formats/
│   └── A2FS/
│       ├── core/
│       ├── include/a2fs/
│       └── tools/
├── kernel/
│   ├── arch/x86_64/
│   ├── core/
│   ├── drivers/storage/
│   ├── include/atl2s/
│   ├── entry.cpp
│   └── kernel_linker.ld
├── system/
│   └── shell/
├── Makefile
├── buildhyper.sh
└── runhyper.sh
```

- `bootloader/`: UEFI loader and boot handoff assembly.
- `documentation/`: A2BP, A2FS, and A2EX specifications.
- `drivers/`: shared or top-level device drivers such as keyboard input.
- `formats/A2FS/`: filesystem on-disk code, headers, and host utilities.
- `kernel/arch/x86_64/`: CPU tables, interrupt handling, Ring 3, and syscalls.
- `kernel/drivers/storage/`: block-device, ATA PIO, and A2FS kernel code.
- `kernel/core/`: kernel entry logic and console.
- `system/shell/`: command interpreter, file-copy support, and program loading.

Build outputs are generated under `build/` and `formats/A2FS/build/`.

## Build and run

The supported scripts and Makefile target a Linux build environment.

### Requirements

- GNU Make.
- x86-64 GNU C++ compiler, linker, and objcopy tools.
- GNU-EFI development headers and libraries.
- NASM-compatible assembler for the assembly sources.
- `parted`, `dosfstools`, and `mtools` for image creation.
- QEMU x86-64 and OVMF firmware for emulation.

On Debian or Ubuntu, the main packages can be installed with:

```bash
sudo apt update
sudo apt install build-essential g++-x86-64-linux-gnu \
  binutils-x86-64-linux-gnu gnu-efi nasm parted dosfstools \
  mtools qemu-system-x86 ovmf
```

The exact OVMF firmware file paths are distribution-dependent. The launcher currently expects:

```text
/usr/share/OVMF/OVMF_CODE_4M.fd
/usr/share/OVMF/OVMF_VARS_4M.fd
```

### Compile

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git
cd ATL2S-HYPER

make clean
make -j"$(nproc)"
```

The main build outputs are:

```text
build/
├── BOOTX64.EFI
└── HYPER.KRN
```

The default `all` target also builds the A2FS host utilities.

### Run in QEMU

Use the repository launcher:

```bash
./runhyper.sh
```

It builds HYPER, prepares a FAT EFI system image, copies the bootloader and kernel into it, and starts QEMU with OVMF. If `build/A2FS.img` exists, the launcher also attaches it as a data disk.

To create a 64 MiB A2FS test image before launching:

```bash
formats/A2FS/build/a2fs-mkfs build/A2FS.img 64
./runhyper.sh
```

## Development roadmap

Work in progress and planned areas include:

- Completing and hardening the A2FS implementation.
- Adding FAT32 support as a separate filesystem driver.
- Expanding the A2EX toolchain and userspace ABI.
- Increasing executable and userspace memory limits.
- Improving memory management and process isolation.
- Expanding hardware-driver coverage.
- Developing native ATL2S utilities and applications.
- Testing on physical UEFI hardware in addition to QEMU.

## Related project

[**ATL2S SQUARE**](https://github.com/painispainyeah/ATL2S-SQUARE) is the 32-bit i386 / legacy BIOS edition of the ATL2S family.

---

**ATL2S HYPER** · x86-64 · UEFI · C++ / Assembly · 0.2.0-dev


## Wiki

The [HYPER wiki](wiki/Home.md) contains architecture, boot, kernel/userspace, storage, shell, and development guides.
