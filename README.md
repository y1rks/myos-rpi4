# MyOS: Raspberry Pi 4 bare-metal starter

This starter builds a 64-bit ARM64 bare-metal kernel. It emits `Hello from MyOS!` through PL011 UART0 on a Raspberry Pi 4.

## Build on Apple Silicon Mac

Requires Homebrew `llvm` and `lld`.

```sh
cd myos-rpi4-starter
./build.sh
file kernel.elf
ls -lh kernel8.img
```

`kernel8.img` is the bootable raw kernel image. This build step does **not** modify your microSD card or execute a simulator.

## What each file does

- `start.S`: AArch64 entry point, parks additional cores, sets stack pointer, calls C kernel.
- `kernel.c`: Writes a string into the PL011 UART transmit data register; assumes firmware has enabled and configured UART0.
- `linker.ld`: Places the image at physical address `0x80000`, adds a 16 KiB stack.
- `build.sh`: Cross-compiles and makes `kernel8.img`.

## Later real-hardware setup

Do not erase an SD card with important files. For Raspberry Pi 4, a working FAT32 boot partition containing matching Raspberry Pi firmware files is needed, plus `kernel8.img`. The boot `config.txt` should enable 64-bit mode, UART and place PL011 UART0 on GPIO14/15:

```
arm_64bit=1
enable_uart=1
dtoverlay=disable-bt
```

GPIO header wiring for 3.3V USB-UART:
- Pi physical pin 6: GND -> adapter GND
- Pi physical pin 8: GPIO14 TX -> adapter RX
- Pi physical pin 10: GPIO15 RX -> adapter TX
- Never connect the adapter's 5V power line to the Pi GPIO.

This example relies on the Raspberry Pi firmware setting up PL011 when UART is enabled. If no text appears, check boot files, UART pin routing, and UART configuration.
