#!/bin/sh
set -eu

CLANG="$(brew --prefix llvm)/bin/clang"
LLD="$(brew --prefix lld)/bin/ld.lld"
OBJCOPY="$(brew --prefix llvm)/bin/llvm-objcopy"

FLAGS="--target=aarch64-none-elf -mcpu=cortex-a72 -ffreestanding -fno-stack-protector -fno-builtin -fno-pic -fno-pie -mgeneral-regs-only -fno-unwind-tables -fno-asynchronous-unwind-tables"

"$CLANG" $FLAGS -c start.S -o start.o
"$CLANG" $FLAGS -c vectors.S -o vectors.o
"$CLANG" $FLAGS -O2 -c kernel.c -o kernel.o
"$CLANG" $FLAGS -O2 -c uart.c -o uart.o
"$CLANG" $FLAGS -O2 -c shell.c -o shell.o
"$CLANG" $FLAGS -O2 -c timer.c -o timer.o
"$CLANG" $FLAGS -O2 -c irq.c -o irq.o
"$CLANG" $FLAGS -O2 -c memory.c -o memory.o
"$CLANG" $FLAGS -O2 -c mmu.c -o mmu.o
"$CLANG" $FLAGS -O2 -c framebuffer.c -o framebuffer.o
"$CLANG" $FLAGS -O2 -c pcie.c -o pcie.o
"$CLANG" $FLAGS -O2 -c mailbox.c -o mailbox.o
"$CLANG" $FLAGS -O2 -c xhci.c -o xhci.o
"$CLANG" $FLAGS -O2 -c hid_keyboard.c -o hid_keyboard.o

"$LLD" -m aarch64elf -T linker.ld \
    start.o vectors.o kernel.o uart.o shell.o timer.o irq.o memory.o mmu.o \
    framebuffer.o pcie.o mailbox.o xhci.o hid_keyboard.o -o kernel.elf

"$OBJCOPY" -O binary kernel.elf kernel8.img

echo "Built: kernel8.img"
