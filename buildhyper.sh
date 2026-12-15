
#!/usr/bin/env bash

set -Eeuo pipefail

# ============================================================
# ATL2S HYPER - Build and ESP Image Generator
# ============================================================

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

BUILD="$ROOT/build"
ESP_IMAGE="$BUILD/HYPER-ESP.img"
ESP_OFFSET=1048576
ESP_SECTORS=2048
ESP_SIZE_MB=64

OVMF_CODE="/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARS="/usr/share/OVMF/OVMF_VARS_4M.fd"

RUN_QEMU=0

if [[ "${1:-}" == "--run" ]]; then
    RUN_QEMU=1
fi

# ------------------------------------------------------------
# Output helpers
# ------------------------------------------------------------

info() {
    echo
    echo "[HYPER] $*"
}

fail() {
    echo
    echo "[ERROR] $*" >&2
    exit 1
}

# ------------------------------------------------------------
# Dependency checks
# ------------------------------------------------------------

info "Checking build dependencies..."

REQUIRED_COMMANDS=(
    make
    parted
    mkfs.fat
    mmd
    mcopy
    mdir
)

for command in "${REQUIRED_COMMANDS[@]}"; do
    command -v "$command" >/dev/null 2>&1 ||
        fail "Missing dependency: $command"
done

# ------------------------------------------------------------
# Clean and compile
# ------------------------------------------------------------

info "Cleaning previous build..."

make clean

info "Compiling ATL2S HYPER..."

make -j"$(nproc)"

[[ -f "$BUILD/BOOTX64.EFI" ]] ||
    fail "BOOTX64.EFI was not generated."

[[ -f "$BUILD/HYPER.KRN" ]] ||
    fail "HYPER.KRN was not generated."

info "Build completed."

# ------------------------------------------------------------
# Validate EFI executable
# ------------------------------------------------------------

info "Checking EFI executable..."

file "$BUILD/BOOTX64.EFI"

if command -v x86_64-linux-gnu-objdump >/dev/null 2>&1; then
    x86_64-linux-gnu-objdump -p "$BUILD/BOOTX64.EFI" |
        grep -E "Magic|Subsystem|AddressOfEntryPoint"
fi

# ------------------------------------------------------------
# Create GPT disk image
# ------------------------------------------------------------

info "Creating fresh EFI system disk..."

rm -f "$ESP_IMAGE"

truncate -s "${ESP_SIZE_MB}M" "$ESP_IMAGE"

parted -s "$ESP_IMAGE" mklabel gpt

parted -s "$ESP_IMAGE" \
    mkpart ESP fat32 1MiB 100%

parted -s "$ESP_IMAGE" \
    set 1 esp on

info "Formatting FAT32 partition..."

mkfs.fat -F 32 \
    --offset="$ESP_SECTORS" \
    "$ESP_IMAGE"

# ------------------------------------------------------------
# Install boot files
# ------------------------------------------------------------

info "Installing bootloader and kernel..."

mmd -i "$ESP_IMAGE@@$ESP_OFFSET" ::/EFI
mmd -i "$ESP_IMAGE@@$ESP_OFFSET" ::/EFI/BOOT

mcopy -i "$ESP_IMAGE@@$ESP_OFFSET" \
    "$BUILD/BOOTX64.EFI" \
    ::/EFI/BOOT/BOOTX64.EFI

mcopy -i "$ESP_IMAGE@@$ESP_OFFSET" \
    "$BUILD/HYPER.KRN" \
    ::/HYPER.KRN

# ------------------------------------------------------------
# Verify ESP
# ------------------------------------------------------------

info "Verifying ESP contents..."

mdir -i "$ESP_IMAGE@@$ESP_OFFSET" ::/
mdir -i "$ESP_IMAGE@@$ESP_OFFSET" ::/EFI/BOOT

info "Checking FAT32 filesystem..."

TEMP_PARTITION="$BUILD/ESP-PARTITION.img"

dd if="$ESP_IMAGE" \
   of="$TEMP_PARTITION" \
   bs=512 \
   skip="$ESP_SECTORS" \
   status=none

if command -v fsck.fat >/dev/null 2>&1; then
    fsck.fat -vn "$TEMP_PARTITION"
fi

rm -f "$TEMP_PARTITION"

# ------------------------------------------------------------
# Summary
# ------------------------------------------------------------

info "============================================"
info "ATL2S HYPER BUILD SUCCESSFUL"
info "============================================"

echo "EFI bootloader: $BUILD/BOOTX64.EFI"
echo "Kernel:         $BUILD/HYPER.KRN"
echo "Boot disk:      $ESP_IMAGE"

echo
echo "To boot:"
echo "  ./build_hyper.sh --run"

# ------------------------------------------------------------
# Optional QEMU launch
# ------------------------------------------------------------

if [[ "$RUN_QEMU" -eq 1 ]]; then

    info "Checking QEMU and OVMF..."

    command -v qemu-system-x86_64 >/dev/null 2>&1 ||
        fail "QEMU is not installed."

    [[ -f "$OVMF_CODE" ]] ||
        fail "OVMF firmware not found: $OVMF_CODE"

    [[ -f "$OVMF_VARS" ]] ||
        fail "OVMF variables template not found: $OVMF_VARS"

    cp "$OVMF_VARS" "$BUILD/OVMF_VARS.fd"

    info "Launching ATL2S HYPER in QEMU..."

mkdir -p build
formats/A2FS/build/a2fs-mkfs build/A2FS.img 64

cp /usr/share/OVMF/OVMF_VARS_4M.fd build/OVMF_VARS-A2FS.fd

qemu-system-x86_64 \
    -machine pc \
    -m 512M \
    -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
    -drive if=pflash,format=raw,file=build/OVMF_VARS-A2FS.fd \
    -drive if=none,id=data,format=raw,file=build/A2FS.img \
    -device ide-hd,drive=data,bus=ide.0,unit=0 \
    -drive if=none,id=boot,format=raw,file=build/HYPER-ESP.img \
    -device ide-hd,drive=boot,bus=ide.1,unit=0,bootindex=1 \
    -net none
fi
