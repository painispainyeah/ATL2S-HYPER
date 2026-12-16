
#!/usr/bin/env bash
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$HERE/build"

cd "$HERE"

echo "=================================="
echo "       ATL2S HYPER Launcher"
echo "=================================="

echo
echo "[1/3] Building HYPER..."
make all

EFI="$BUILD/BOOTX64.EFI"
KERNEL="$BUILD/HYPER.KRN"
ESP="$BUILD/HYPER-ESP.img"
A2FS="$BUILD/A2FS.img"

for file in "$EFI" "$KERNEL"; do
    if [ ! -f "$file" ]; then
        echo "ERROR: Missing build output: $file"
        exit 1
    fi
done

echo
echo "[2/3] Preparing UEFI boot image..."

if ! command -v mformat >/dev/null 2>&1; then
    sudo apt-get install -y mtools
fi

truncate -s 64M "$ESP"

mformat -i "$ESP" -F ::
mmd -i "$ESP" ::/EFI
mmd -i "$ESP" ::/EFI/BOOT

# Install the UEFI bootloader.
mcopy -i "$ESP" "$EFI" ::/EFI/BOOT/BOOTX64.EFI

# Install the kernel at the filesystem root.
mcopy -i "$ESP" "$KERNEL" ::/HYPER.KRN

echo
echo "ESP contents:"
mdir -i "$ESP" ::
mdir -i "$ESP" ::/EFI/BOOT

OVMF_CODE="/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARS_SOURCE="/usr/share/OVMF/OVMF_VARS_4M.fd"
OVMF_VARS="$BUILD/OVMF_VARS.fd"

if [ ! -f "$OVMF_CODE" ] || [ ! -f "$OVMF_VARS_SOURCE" ]; then
    echo "ERROR: OVMF firmware files missing."
    exit 1
fi

cp "$OVMF_VARS_SOURCE" "$OVMF_VARS"

echo
echo "[3/3] Launching ATL2S HYPER..."

QEMU_ARGS=(
    -machine pc
    -m 512M
    -drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODE"
    -drive "if=pflash,format=raw,file=$OVMF_VARS"
    -drive "file=$ESP,format=raw,if=none,id=esp"
    -device "ide-hd,drive=esp,bus=ide.1"
    -serial stdio
    -no-reboot
    -no-reboot -no-shutdown
    -d int,cpu_reset,guest_errors 
    -D qemu-crash.log
)

if [ -f "$A2FS" ]; then
    QEMU_ARGS+=(
        -drive "file=$A2FS,format=raw,if=ide,index=0"
    )
else
    echo "WARNING: A2FS image not found at $A2FS"
fi

qemu-system-x86_64 "${QEMU_ARGS[@]}"
