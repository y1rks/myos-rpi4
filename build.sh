#!/bin/sh
set -eu

cd "$(dirname "$0")"

LLVM_BIN="$(brew --prefix llvm)/bin"
LLD="$(brew --prefix lld)/bin/ld.lld"
BUILD_DIR=build
FLAGS="--target=aarch64-none-elf -mcpu=cortex-a72 -ffreestanding -fno-stack-protector -fno-builtin -fno-pic -fno-pie -mgeneral-regs-only -fno-unwind-tables -fno-asynchronous-unwind-tables"

mkdir -p "$BUILD_DIR"
set --
for source in start.S vectors.S kernel.c uart.c shell.c timer.c irq.c memory.c mmu.c \
              framebuffer.c pcie.c mailbox.c xhci.c hid_keyboard.c; do
    object="$BUILD_DIR/${source%.*}.o"
    "$LLVM_BIN/clang" $FLAGS -O2 -c "$source" -o "$object"
    set -- "$@" "$object"
done

"$LLD" -m aarch64elf -T linker.ld "$@" -o "$BUILD_DIR/kernel.elf"
"$LLVM_BIN/llvm-objcopy" -O binary "$BUILD_DIR/kernel.elf" "$BUILD_DIR/kernel8.img"
echo "Built: $BUILD_DIR/kernel8.img"
