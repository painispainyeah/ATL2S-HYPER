
CXX = x86_64-linux-gnu-g++
LD = x86_64-linux-gnu-ld
OBJCOPY = x86_64-linux-gnu-objcopy

EFIINC = /usr/include/efi
EFILIB = /usr/lib

EFI_LINKER_SCRIPT = $(EFILIB)/elf_x86_64_efi.lds
EFI_CRT = $(EFILIB)/crt0-efi-x86_64.o

BUILD = build

EFI_CXXFLAGS = \
        -I$(EFIINC) \
        -I$(EFIINC)/x86_64 \
        -I$(EFIINC)/protocol \
        -DEFI_FUNCTION_WRAPPER \
        -fpic \
        -fshort-wchar \
        -mno-red-zone \
        -fno-stack-protector \
        -fno-exceptions \
        -fno-rtti \
        -fno-builtin \
        -fno-unwind-tables \
        -fno-asynchronous-unwind-tables \
        -Wall -Wextra -O2

KERNEL_CXXFLAGS = \
        -ffreestanding \
        -fno-exceptions \
        -fno-rtti \
        -fno-stack-protector \
        -fno-pic \
        -fno-pie \
        -fno-builtin \
        -fno-unwind-tables \
        -fno-asynchronous-unwind-tables \
        -mno-red-zone \
        -mno-mmx \
        -mno-sse \
        -mno-sse2 \
        -mcmodel=small \
        -O2 -Wall -Wextra \
        -Ikernel/include \
        -Iformats/A2FS/include

.PHONY: all clean tools kernel

all: $(BUILD)/BOOTX64.EFI $(BUILD)/HYPER.KRN tools

$(BUILD):
	mkdir -p $(BUILD)

# --------------------------------------------------
# UEFI BOOTLOADER
# --------------------------------------------------

$(BUILD)/bootx64.o: bootloader/bootx64.cpp | $(BUILD)
	$(CXX) $(EFI_CXXFLAGS) -c $< -o $@

$(BUILD)/handoff.o: bootloader/handoff.S | $(BUILD)
	$(CXX) -c -fpic -mno-red-zone $< -o $@

$(BUILD)/bootx64.so: $(BUILD)/bootx64.o $(BUILD)/handoff.o
	$(LD) -nostdlib -znocombreloc \
                -T $(EFI_LINKER_SCRIPT) \
                -shared -Bsymbolic \
                $(EFI_CRT) \
                $(BUILD)/bootx64.o \
                $(BUILD)/handoff.o \
                -L$(EFILIB) -lefi -lgnuefi \
                -o $@

$(BUILD)/BOOTX64.EFI: $(BUILD)/bootx64.so
	$(OBJCOPY) \
                -I elf64-x86-64 \
                -O efi-app-x86_64 \
                -j .text \
                -j .sdata \
                -j .data \
                -j .bss \
                -j .dynamic \
                -j .dynsym \
                -j .dynstr \
                -j .rela \
                -j .rel \
                -j .reloc \
                -j .rodata \
                $< $@

# --------------------------------------------------
# KERNEL CORE
# --------------------------------------------------

$(BUILD)/entry.o: kernel/entry.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/main.o: kernel/core/main.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/console.o: kernel/core/console.cpp kernel/core/console.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/compositor.o: kernel/core/compositor.cpp kernel/include/atl2s/compositor.hpp kernel/core/console.hpp kernel/include/atl2s/physical_memory.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/process.o: kernel/core/process.cpp kernel/include/atl2s/process.hpp kernel/include/atl2s/compositor.hpp kernel/include/atl2s/address_space.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/physical_memory.o: kernel/core/physical_memory.cpp kernel/include/atl2s/physical_memory.hpp kernel/include/atl2s/boot_info.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/keyboard.o: drivers/keyboard.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/mouse.o: drivers/mouse.cpp drivers/mouse.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/shell.o: system/shell/shell.cpp system/shell/shell.hpp system/shell/copy.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/a2fs.o: formats/A2FS/core/ondisk.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

# --------------------------------------------------
# STORAGE SUBSYSTEM
# --------------------------------------------------

$(BUILD)/block_device.o: kernel/drivers/storage/block_device.cpp kernel/drivers/storage/block_device.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/ata_pio.o: kernel/drivers/storage/ata_pio.cpp kernel/drivers/storage/ata_pio.hpp kernel/drivers/storage/block_device.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/storage_init.o: kernel/drivers/storage/storage_init.cpp kernel/drivers/storage/ata_pio.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/a2fs_driver.o: kernel/drivers/storage/a2fs.cpp kernel/drivers/storage/a2fs.hpp kernel/drivers/storage/block_device.hpp formats/A2FS/include/a2fs/ondisk.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

# --------------------------------------------------
# X86-64 ARCHITECTURE
# --------------------------------------------------

$(BUILD)/gdt.o: kernel/arch/x86_64/gdt.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/idt.o: kernel/arch/x86_64/idt.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/gdt_load.o: kernel/arch/x86_64/gdt_load.S | $(BUILD)
	$(CXX) -c -mno-red-zone $< -o $@

$(BUILD)/isr.o: kernel/arch/x86_64/isr.S | $(BUILD)
	$(CXX) -c -mno-red-zone $< -o $@

$(BUILD)/ring3.o: kernel/arch/x86_64/ring3.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/address_space.o: kernel/arch/x86_64/address_space.cpp kernel/include/atl2s/address_space.hpp kernel/include/atl2s/physical_memory.hpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/syscall.o: kernel/arch/x86_64/syscall.cpp | $(BUILD)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

$(BUILD)/syscall_entry.o: kernel/arch/x86_64/syscall_entry.S | $(BUILD)
	$(CXX) -c -mno-red-zone $< -o $@

$(BUILD)/ring3_enter.o: kernel/arch/x86_64/ring3_enter.S | $(BUILD)
	$(CXX) -c -mno-red-zone $< -o $@

$(BUILD)/user_test.o: kernel/arch/x86_64/user_test.S | $(BUILD)
	$(CXX) -c -mno-red-zone $< -o $@

# --------------------------------------------------
# KERNEL LINK
# --------------------------------------------------

$(BUILD)/HYPER.KRN: \
        $(BUILD)/entry.o \
        $(BUILD)/main.o \
        $(BUILD)/console.o \
        $(BUILD)/compositor.o \
        $(BUILD)/physical_memory.o \
        $(BUILD)/process.o \
        $(BUILD)/keyboard.o \
        $(BUILD)/mouse.o \
        $(BUILD)/shell.o \
        $(BUILD)/a2fs.o \
        $(BUILD)/block_device.o \
        $(BUILD)/ata_pio.o \
        $(BUILD)/storage_init.o \
        $(BUILD)/a2fs_driver.o \
        $(BUILD)/gdt.o \
        $(BUILD)/idt.o \
        $(BUILD)/gdt_load.o \
        $(BUILD)/isr.o \
        $(BUILD)/ring3.o \
        $(BUILD)/address_space.o \
        $(BUILD)/syscall.o \
        $(BUILD)/syscall_entry.o \
        $(BUILD)/ring3_enter.o \
        $(BUILD)/user_test.o \
        kernel/kernel_linker.ld
	$(LD) -nostdlib -z max-page-size=0x1000 \
                -T kernel/kernel_linker.ld \
                -o $@ $(filter %.o,$^)

kernel: $(BUILD)/HYPER.KRN

# --------------------------------------------------
# A2FS TOOLS
# --------------------------------------------------

tools:
	$(MAKE) -C formats/A2FS

# --------------------------------------------------
# CLEAN
# --------------------------------------------------

clean:
	rm -rf $(BUILD)
	$(MAKE) -C formats/A2FS clean
