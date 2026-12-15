
#include <efi.h>
#include <efilib.h>
#include <stdint.h>

#define EFI_TEXT(s) reinterpret_cast<const CHAR16*>(L##s)

#define UEFI_CALL(fn, count, ...) \
    uefi_call_wrapper((void*)(fn), count, ##__VA_ARGS__)

#define ELF_MAGIC          0x464C457Fu
#define ELFCLASS64         2
#define ELFDATA2LSB        1
#define ET_EXEC            2
#define EM_X86_64          62

#define PT_LOAD            1
#define PF_X               1

#define ELF_MAX_PHDRS      64
#define ELF_MAX_SIZE       (16ULL * 1024 * 1024)

#define PAGE_SIZE          4096ULL
#define KERNEL_STACK_PAGES 64
#define KERNEL_STACK_SIZE  (KERNEL_STACK_PAGES * PAGE_SIZE)
#define MEMORY_MAP_EXTRA   (256ULL * 1024)

#define A2BT_SIGNATURE     0x54423241u
#define A2BP_VERSION       1u
#define A2_PLATFORM_HYPER  2u
#define A2_BOOT_UEFI       2u

#pragma pack(push, 1)

struct Elf64Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct Elf64ProgramHeader {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
};

struct A2BootInfo {
    uint32_t signature;
    uint32_t version;
    uint32_t platform;
    uint32_t boot_mode;

    uint64_t memory_map;
    uint64_t memory_map_size;
    uint64_t descriptor_size;

    uint32_t descriptor_version;
    uint32_t reserved;

    uint64_t framebuffer;

    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_format;
};

#pragma pack(pop)

static_assert(sizeof(Elf64Header) == 64, "Invalid ELF header");
static_assert(sizeof(Elf64ProgramHeader) == 56, "Invalid ELF program header");
static_assert(sizeof(A2BootInfo) == 72, "Invalid boot information");

struct LoadedSegment {
    EFI_PHYSICAL_ADDRESS address;
    UINTN pages;
};

static LoadedSegment g_segments[ELF_MAX_PHDRS];
static UINTN g_segment_count = 0;
static UINTN g_load_stage = 0;

extern "C"
__attribute__((sysv_abi, noreturn))
void hyper_handoff(UINT64 entry, A2BootInfo* boot, UINT64 stack_top);

static void HaltForever() {
    for (;;) {
        __asm__ __volatile__("cli; hlt");
    }
}

/*
 * Local memory routines.
 *
 * These deliberately avoid calls into external memory helpers
 * while loading the kernel.
 */
static void ByteCopy(void* destination, const void* source, UINTN size) {
    volatile uint8_t* dst = (volatile uint8_t*)destination;
    const volatile uint8_t* src = (const volatile uint8_t*)source;

    for (UINTN i = 0; i < size; ++i)
        dst[i] = src[i];
}

static void ByteZero(void* destination, UINTN size) {
    volatile uint8_t* dst = (volatile uint8_t*)destination;

    for (UINTN i = 0; i < size; ++i)
        dst[i] = 0;
}

static void Error(const CHAR16* message, EFI_STATUS status) {
    Print(EFI_TEXT("\r\nATL2S HYPER ERROR: %s\r\n"), message);
    Print(EFI_TEXT("Failure stage: %lu\r\n"), (UINT64)g_load_stage);
    Print(EFI_TEXT("EFI status: 0x%lx\r\n"), (UINT64)status);
}

static void FreeLoadedSegments(EFI_BOOT_SERVICES* bs) {
    for (UINTN i = 0; i < g_segment_count; ++i) {
        UEFI_CALL(
            bs->FreePages,
            2,
            g_segments[i].address,
            g_segments[i].pages
        );
    }

    g_segment_count = 0;
}

static EFI_STATUS AllocateKernelStack(
    EFI_BOOT_SERVICES* bs,
    EFI_PHYSICAL_ADDRESS* stack_base,
    UINT64* stack_top
) {
    *stack_base = 0;
    *stack_top = 0;

    EFI_STATUS status = UEFI_CALL(
        bs->AllocatePages,
        4,
        AllocateAnyPages,
        EfiLoaderData,
        (UINTN)KERNEL_STACK_PAGES,
        stack_base
    );

    if (EFI_ERROR(status))
        return status;

    *stack_top = *stack_base + KERNEL_STACK_SIZE;

    return EFI_SUCCESS;
}

/* ---------------------------------------------------------
   FILE LOADING
   --------------------------------------------------------- */

static EFI_STATUS LoadKernelFile(
    EFI_HANDLE image,
    EFI_SYSTEM_TABLE* st,
    void** buffer,
    UINTN* size
) {
    *buffer = nullptr;
    *size = 0;

    EFI_BOOT_SERVICES* bs = st->BootServices;
    EFI_LOADED_IMAGE* loaded = nullptr;

    g_load_stage = 1;

    EFI_STATUS status = UEFI_CALL(
        bs->HandleProtocol,
        3,
        image,
        &LoadedImageProtocol,
        (void**)&loaded
    );

    if (EFI_ERROR(status) || !loaded)
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;

    Print(EFI_TEXT("[1] Loaded image protocol OK.\r\n"));

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* fs = nullptr;

    g_load_stage = 2;

    status = UEFI_CALL(
        bs->HandleProtocol,
        3,
        loaded->DeviceHandle,
        &FileSystemProtocol,
        (void**)&fs
    );

    if (EFI_ERROR(status) || !fs)
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;

    Print(EFI_TEXT("[2] Filesystem protocol OK.\r\n"));

    EFI_FILE_HANDLE root = nullptr;

    g_load_stage = 3;

    status = UEFI_CALL(fs->OpenVolume, 2, fs, &root);

    if (EFI_ERROR(status) || !root)
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;

    Print(EFI_TEXT("[3] Volume opened.\r\n"));

    EFI_FILE_HANDLE file = nullptr;

    g_load_stage = 4;

    status = UEFI_CALL(
        root->Open,
        5,
        root,
        &file,
        const_cast<CHAR16*>(EFI_TEXT("\\HYPER.KRN")),
        EFI_FILE_MODE_READ,
        0
    );

    if (EFI_ERROR(status) || !file) {
        UEFI_CALL(root->Close, 1, root);
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;
    }

    Print(EFI_TEXT("[4] Kernel file opened.\r\n"));

    UINTN info_size = 0;

    g_load_stage = 5;

    status = UEFI_CALL(
        file->GetInfo,
        4,
        file,
        &gEfiFileInfoGuid,
        &info_size,
        nullptr
    );

    if (status != EFI_BUFFER_TOO_SMALL) {
        UEFI_CALL(file->Close, 1, file);
        UEFI_CALL(root->Close, 1, root);
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;
    }

    EFI_FILE_INFO* info = nullptr;

    g_load_stage = 6;

    status = UEFI_CALL(
        bs->AllocatePool,
        3,
        EfiLoaderData,
        info_size,
        (void**)&info
    );

    if (EFI_ERROR(status)) {
        UEFI_CALL(file->Close, 1, file);
        UEFI_CALL(root->Close, 1, root);
        return status;
    }

    g_load_stage = 7;

    status = UEFI_CALL(
        file->GetInfo,
        4,
        file,
        &gEfiFileInfoGuid,
        &info_size,
        info
    );

    if (EFI_ERROR(status)) {
        UEFI_CALL(bs->FreePool, 1, info);
        UEFI_CALL(file->Close, 1, file);
        UEFI_CALL(root->Close, 1, root);
        return status;
    }

    if (info->FileSize == 0 || info->FileSize > ELF_MAX_SIZE) {
        UEFI_CALL(bs->FreePool, 1, info);
        UEFI_CALL(file->Close, 1, file);
        UEFI_CALL(root->Close, 1, root);
        return EFI_LOAD_ERROR;
    }

    UINTN file_size = (UINTN)info->FileSize;

    UEFI_CALL(bs->FreePool, 1, info);

    void* file_buffer = nullptr;

    g_load_stage = 8;

    status = UEFI_CALL(
        bs->AllocatePool,
        3,
        EfiLoaderData,
        file_size,
        &file_buffer
    );

    if (EFI_ERROR(status)) {
        UEFI_CALL(file->Close, 1, file);
        UEFI_CALL(root->Close, 1, root);
        return status;
    }

    UINTN read_size = file_size;

    g_load_stage = 9;

    status = UEFI_CALL(file->Read, 3, file, &read_size, file_buffer);

    UEFI_CALL(file->Close, 1, file);
    UEFI_CALL(root->Close, 1, root);

    if (EFI_ERROR(status) || read_size != file_size) {
        UEFI_CALL(bs->FreePool, 1, file_buffer);
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;
    }

    *buffer = file_buffer;
    *size = file_size;

    g_load_stage = 10;

    Print(
        EFI_TEXT("[10] Kernel loaded successfully: %lu bytes.\r\n"),
        (UINT64)file_size
    );

    return EFI_SUCCESS;
}

/* ---------------------------------------------------------
   ELF VALIDATION
   --------------------------------------------------------- */

static EFI_STATUS ValidateElf(
    const Elf64Header* elf,
    UINTN file_size
) {
    if (file_size < sizeof(Elf64Header))
        return EFI_LOAD_ERROR;

    if (elf->ident[0] != 0x7F ||
        elf->ident[1] != 'E' ||
        elf->ident[2] != 'L' ||
        elf->ident[3] != 'F')
        return EFI_LOAD_ERROR;

    if (elf->ident[4] != ELFCLASS64 ||
        elf->ident[5] != ELFDATA2LSB ||
        elf->ident[6] != 1)
        return EFI_LOAD_ERROR;

    if (elf->type != ET_EXEC ||
        elf->machine != EM_X86_64 ||
        elf->version != 1)
        return EFI_LOAD_ERROR;

    if (elf->ehsize != sizeof(Elf64Header) ||
        elf->phentsize != sizeof(Elf64ProgramHeader))
        return EFI_LOAD_ERROR;

    if (elf->phnum == 0 || elf->phnum > ELF_MAX_PHDRS)
        return EFI_LOAD_ERROR;

    if (elf->phoff > file_size)
        return EFI_LOAD_ERROR;

    UINT64 phdr_bytes =
        (UINT64)elf->phnum * sizeof(Elf64ProgramHeader);

    if (phdr_bytes > file_size - elf->phoff)
        return EFI_LOAD_ERROR;

    return EFI_SUCCESS;
}

/* ---------------------------------------------------------
   ELF SEGMENT LOADING
   --------------------------------------------------------- */

static EFI_STATUS LoadElfSegments(
    EFI_SYSTEM_TABLE* st,
    const void* file_buffer,
    UINTN file_size,
    const Elf64Header* elf
) {
    EFI_BOOT_SERVICES* bs = st->BootServices;

    const uint8_t* file = (const uint8_t*)file_buffer;
    const Elf64ProgramHeader* phdrs =
        (const Elf64ProgramHeader*)(file + elf->phoff);

    bool entry_is_executable = false;
    g_segment_count = 0;

    for (UINTN i = 0; i < elf->phnum; ++i) {
        const Elf64ProgramHeader* ph = &phdrs[i];

        if (ph->type != PT_LOAD || ph->memsz == 0)
            continue;

        g_load_stage = 20 + i;

        if (ph->filesz > ph->memsz ||
            ph->offset > file_size ||
            ph->filesz > file_size - ph->offset ||
            ph->memsz > UINT64_MAX - ph->paddr) {
            FreeLoadedSegments(bs);
            return EFI_LOAD_ERROR;
        }

        if (ph->align > 1 &&
            ((ph->align & (ph->align - 1)) != 0 ||
             (ph->offset % ph->align) !=
             (ph->vaddr % ph->align))) {
            FreeLoadedSegments(bs);
            return EFI_LOAD_ERROR;
        }

        UINT64 address = ph->paddr ? ph->paddr : ph->vaddr;

        if (address != ph->vaddr ||
            address < 0x100000 ||
            address >= 0x0000800000000000ULL) {
            FreeLoadedSegments(bs);
            return EFI_LOAD_ERROR;
        }

        UINT64 end = address + ph->memsz;

        if (end >= 0x0000800000000000ULL ||
            end > UINT64_MAX - (PAGE_SIZE - 1)) {
            FreeLoadedSegments(bs);
            return EFI_LOAD_ERROR;
        }

        UINT64 page_start = address & ~(PAGE_SIZE - 1);
        UINT64 page_end =
            (end + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

        UINT64 pages64 = (page_end - page_start) / PAGE_SIZE;

        if (pages64 == 0 ||
            pages64 > (UINTN)-1 ||
            g_segment_count >= ELF_MAX_PHDRS) {
            FreeLoadedSegments(bs);
            return EFI_LOAD_ERROR;
        }

        UINTN pages = (UINTN)pages64;

        for (UINTN j = 0; j < g_segment_count; ++j) {
            UINT64 old_start = g_segments[j].address;
            UINT64 old_end =
                old_start + (UINT64)g_segments[j].pages * PAGE_SIZE;

            if (page_start < old_end && page_end > old_start) {
                FreeLoadedSegments(bs);
                return EFI_LOAD_ERROR;
            }
        }

        /*
         * Reserve the exact physical address required by ET_EXEC.
         */
        EFI_PHYSICAL_ADDRESS allocation = page_start;

        status:
        {
            EFI_STATUS status = UEFI_CALL(
                bs->AllocatePages,
                4,
                AllocateAddress,
                EfiLoaderData,
                pages,
                &allocation
            );

            if (EFI_ERROR(status)) {
                FreeLoadedSegments(bs);
                return status;
            }
        }

        g_segments[g_segment_count].address = allocation;
        g_segments[g_segment_count].pages = pages;
        ++g_segment_count;

        /*
         * The allocation is identity-addressable in the UEFI
         * environment. Copy and clear without external helpers.
         */
        volatile uint8_t* destination =
            (volatile uint8_t*)(uintptr_t)address;

        const volatile uint8_t* source =
            (const volatile uint8_t*)(file + ph->offset);

        for (UINT64 b = 0; b < ph->filesz; ++b)
            destination[b] = source[b];

        for (UINT64 b = ph->filesz; b < ph->memsz; ++b)
            destination[b] = 0;

        if ((ph->flags & PF_X) &&
            elf->entry >= address &&
            elf->entry < end)
            entry_is_executable = true;

        Print(
            EFI_TEXT("Loaded segment %u at 0x%lx, size %lu bytes\r\n"),
            (UINT32)i,
            address,
            ph->memsz
        );
    }

    if (g_segment_count == 0 || !entry_is_executable) {
        FreeLoadedSegments(bs);
        return EFI_LOAD_ERROR;
    }

    return EFI_SUCCESS;
}

/* ---------------------------------------------------------
   FRAMEBUFFER
   --------------------------------------------------------- */

static void FillFramebufferInfo(
    EFI_SYSTEM_TABLE* st,
    A2BootInfo* boot
) {
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = nullptr;

    EFI_STATUS status = UEFI_CALL(
        st->BootServices->LocateProtocol,
        3,
        &GraphicsOutputProtocol,
        nullptr,
        (void**)&gop
    );

    if (EFI_ERROR(status) ||
        !gop ||
        !gop->Mode ||
        !gop->Mode->Info)
        return;

    boot->framebuffer = gop->Mode->FrameBufferBase;
    boot->framebuffer_width =
        gop->Mode->Info->HorizontalResolution;
    boot->framebuffer_height =
        gop->Mode->Info->VerticalResolution;
    boot->framebuffer_pitch =
        gop->Mode->Info->PixelsPerScanLine * 4;
    boot->framebuffer_format =
        (uint32_t)gop->Mode->Info->PixelFormat;
}

/* ---------------------------------------------------------
   EXIT BOOT SERVICES
   --------------------------------------------------------- */

static EFI_STATUS ExitFirmware(
    EFI_HANDLE image,
    EFI_SYSTEM_TABLE* st,
    A2BootInfo* boot
) {
    EFI_BOOT_SERVICES* bs = st->BootServices;

    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN descriptor_size = 0;
    UINT32 descriptor_version = 0;

    EFI_STATUS status = UEFI_CALL(
        bs->GetMemoryMap,
        5,
        &map_size,
        nullptr,
        &map_key,
        &descriptor_size,
        &descriptor_version
    );

    if (status != EFI_BUFFER_TOO_SMALL || descriptor_size == 0)
        return EFI_ERROR(status) ? status : EFI_LOAD_ERROR;

    if (map_size > (UINTN)-1 - MEMORY_MAP_EXTRA)
        return EFI_OUT_OF_RESOURCES;

    UINTN capacity = map_size + MEMORY_MAP_EXTRA;
    void* memory_map = nullptr;

    status = UEFI_CALL(
        bs->AllocatePool,
        3,
        EfiLoaderData,
        capacity,
        &memory_map
    );

    if (EFI_ERROR(status))
        return status;

    for (UINTN attempt = 0; attempt < 8; ++attempt) {
        map_size = capacity;

        status = UEFI_CALL(
            bs->GetMemoryMap,
            5,
            &map_size,
            (EFI_MEMORY_DESCRIPTOR*)memory_map,
            &map_key,
            &descriptor_size,
            &descriptor_version
        );

        if (EFI_ERROR(status)) {
            UEFI_CALL(bs->FreePool, 1, memory_map);
            return status;
        }

        if (descriptor_size == 0 ||
            map_size % descriptor_size != 0) {
            UEFI_CALL(bs->FreePool, 1, memory_map);
            return EFI_LOAD_ERROR;
        }

        boot->memory_map = (uint64_t)(uintptr_t)memory_map;
        boot->memory_map_size = map_size;
        boot->descriptor_size = descriptor_size;
        boot->descriptor_version = descriptor_version;

        status = UEFI_CALL(
            bs->ExitBootServices,
            2,
            image,
            map_key
        );

        if (status == EFI_SUCCESS)
            return EFI_SUCCESS;

        if (status != EFI_INVALID_PARAMETER)
            return status;
    }

    return EFI_ABORTED;
}

/* ---------------------------------------------------------
   EFI ENTRY POINT
   --------------------------------------------------------- */

extern "C"
EFI_STATUS EFIAPI efi_main(
    EFI_HANDLE image,
    EFI_SYSTEM_TABLE* st
) {
    InitializeLib(image, st);

    Print(EFI_TEXT("\r\nATL2S HYPER UEFI BOOTLOADER\r\n"));
    Print(EFI_TEXT("==========================\r\n"));
    Print(EFI_TEXT("Firmware initialized.\r\n"));
    Print(EFI_TEXT("Loading HYPER.KRN...\r\n"));

    void* kernel_file = nullptr;
    UINTN kernel_size = 0;

    EFI_STATUS status = LoadKernelFile(
        image, st, &kernel_file, &kernel_size
    );

    if (EFI_ERROR(status)) {
        Error(EFI_TEXT("Could not load kernel file"), status);
        return status;
    }

    const Elf64Header* elf = (const Elf64Header*)kernel_file;

    status = ValidateElf(elf, kernel_size);

    if (EFI_ERROR(status)) {
        Error(EFI_TEXT("Invalid ELF64 kernel"), status);
        UEFI_CALL(st->BootServices->FreePool, 1, kernel_file);
        return status;
    }

    UINT64 entry = elf->entry;

    Print(EFI_TEXT("ELF64 header validated.\r\n"));
    Print(EFI_TEXT("Kernel entry: 0x%lx\r\n"), entry);
    Print(EFI_TEXT("Loading ELF segments...\r\n"));

    status = LoadElfSegments(st, kernel_file, kernel_size, elf);

    if (EFI_ERROR(status)) {
        Error(EFI_TEXT("Could not load ELF segments"), status);
        UEFI_CALL(st->BootServices->FreePool, 1, kernel_file);
        return status;
    }

    UEFI_CALL(st->BootServices->FreePool, 1, kernel_file);
    kernel_file = nullptr;

    Print(EFI_TEXT("All kernel segments loaded.\r\n"));

    A2BootInfo* boot = nullptr;

    status = UEFI_CALL(
        st->BootServices->AllocatePool,
        3,
        EfiLoaderData,
        sizeof(A2BootInfo),
        (void**)&boot
    );

    if (EFI_ERROR(status)) {
        Error(EFI_TEXT("Could not allocate boot information"), status);
        FreeLoadedSegments(st->BootServices);
        return status;
    }

    ByteZero(boot, sizeof(A2BootInfo));

    boot->signature = A2BT_SIGNATURE;
    boot->version = A2BP_VERSION;
    boot->platform = A2_PLATFORM_HYPER;
    boot->boot_mode = A2_BOOT_UEFI;

    FillFramebufferInfo(st, boot);

    EFI_PHYSICAL_ADDRESS stack_base = 0;
    UINT64 stack_top = 0;

    status = AllocateKernelStack(
        st->BootServices,
        &stack_base,
        &stack_top
    );

    if (EFI_ERROR(status)) {
        Error(EFI_TEXT("Could not allocate kernel stack"), status);
        UEFI_CALL(st->BootServices->FreePool, 1, boot);
        FreeLoadedSegments(st->BootServices);
        return status;
    }

    Print(EFI_TEXT("Kernel stack allocated at 0x%lx.\r\n"), stack_base);
    Print(EFI_TEXT("Boot information prepared.\r\n"));
    Print(EFI_TEXT("Exiting UEFI Boot Services...\r\n"));

    status = ExitFirmware(image, st, boot);

    if (EFI_ERROR(status))
        HaltForever();

    hyper_handoff(entry, boot, stack_top);

    __builtin_unreachable();
}
