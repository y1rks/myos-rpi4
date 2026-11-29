#!/bin/sh
set -eu

CLANG="$(brew --prefix llvm)/bin/clang"
LLD="$(brew --prefix lld)/bin/ld.lld"
OBJCOPY="$(brew --prefix llvm)/bin/llvm-objcopy"

FLAGS="--target=aarch64-none-elf -mcpu=cortex-a72 -ffreestanding -fno-stack-protector -fno-builtin -fno-pic -fno-pie"

"$CLANG" $FLAGS -c start.S -o start.o
"$CLANG" $FLAGS -O2 -c kernel.c -o kernel.o
"$CLANG" $FLAGS -O2 -c uart.c -o uart.o
"$CLANG" $FLAGS -O2 -c shell.c -o shell.o
"$CLANG" $FLAGS -O2 -c timer.c -o timer.o

"$LLD" -m aarch64elf -T linker.ld \
    start.o kernel.o uart.o shell.o timer.o -o kernel.elf

"$OBJCOPY" -O binary kernel.elf kernel8.img

echo "Built: kernel8.img"
