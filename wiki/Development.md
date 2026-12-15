# HYPER Build and Development

## Build environment

The documented build path is Linux (including WSL) with GNU Make and an x86-64 cross-capable toolchain.

Main requirements:

- GNU Make.
- x86-64 GNU C++ compiler and binutils.
- GNU-EFI headers and libraries.
- NASM-compatible assembler.
- `parted`, `dosfstools`, and `mtools` for image creation.
- QEMU x86-64 and OVMF firmware for emulation.

On Debian or Ubuntu:

```bash
sudo apt update
sudo apt install build-essential g++-x86-64-linux-gnu \
  binutils-x86-64-linux-gnu gnu-efi nasm parted dosfstools \
  mtools qemu-system-x86 ovmf
```

The launcher expects OVMF firmware files at common paths such as:

```text
/usr/share/OVMF/OVMF_CODE_4M.fd
/usr/share/OVMF/OVMF_VARS_4M.fd
```

Firmware paths vary by distribution.

## Build

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git
cd ATL2S-HYPER
make clean
make -j"$(nproc)"
```

The principal outputs are:

```text
build/
├── BOOTX64.EFI
└── HYPER.KRN
```

The default build also builds the A2FS host utilities.

## Run in QEMU

```bash
./runhyper.sh
```

The launcher prepares a FAT EFI System Partition, places the boot application at `EFI/BOOT/BOOTX64.EFI`, copies the kernel, and launches QEMU with OVMF. When an A2FS image exists, it can also be attached as a separate data disk.

To create a disposable 64 MiB A2FS image:

```bash
formats/A2FS/build/a2fs-mkfs build/A2FS.img 64
./runhyper.sh
```

The virtual disk ordering matters to the current ATA driver. Keep the ESP and A2FS data disk attached in the order expected by the launcher and driver.

## Development principles

- Keep UEFI loader code separate from kernel architecture code.
- Treat A2BP, A2FS, and A2EX as explicit interfaces that need coordinated versioning.
- Test the host format tools against disposable images before testing kernel integration.
- Separate package validation failures from ELF loader failures and runtime faults.
- Do not infer physical hardware support from QEMU-only testing.
- Record known limitations instead of documenting unfinished behavior as complete.

## Active work areas

The HYPER issue tracker groups work around boot reliability, memory and process execution, A2EX, A2FS, drivers and services, shell utilities, and automated build/boot validation.

See [open HYPER issues](https://github.com/painispainyeah/ATL2S-HYPER/issues).
