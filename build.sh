#!/bin/sh
set -eu

if command -v brew >/dev/null 2>&1; then
  CLANG="$(brew --prefix llvm)/bin/clang"
  LLD="$(brew --prefix lld)/bin/ld.lld"
  OBJCOPY="$(brew --prefix llvm)/bin/llvm-objcopy"
else
  CLANG=clang
  LLD=ld.lld
  OBJCOPY=llvm-objcopy
fi

FLAGS="--target=aarch64-none-elf -mcpu=cortex-a72 -ffreestanding -fno-stack-protector -fno-builtin -fno-pic -fno-pie -mgeneral-regs-only -fno-unwind-tables -fno-asynchronous-unwind-tables"

"$CLANG" $FLAGS -c start.S -o start.o
"$CLANG" $FLAGS -c vectors.S -o vectors.o
"$CLANG" $FLAGS -O2 -c kernel.c -o kernel.o
"$CLANG" $FLAGS -O2 -c uart.c -o uart.o
"$CLANG" $FLAGS -O2 -c shell.c -o shell.o
"$CLANG" $FLAGS -O2 -c timer.c -o timer.o
"$CLANG" $FLAGS -O2 -c irq.c -o irq.o

"$LLD" -m aarch64elf -T linker.ld start.o vectors.o kernel.o uart.o shell.o timer.o irq.o -o kernel.elf
"$OBJCOPY" -O binary kernel.elf kernel8.img

echo "Built: kernel8.img"
