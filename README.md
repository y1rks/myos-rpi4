# MyOS — Raspberry Pi 4 bare-metal kernel

Learning project for a 64-bit ARM64 bare-metal OS on Raspberry Pi 4.

## Versions

- v0.1: Boot the kernel and print text using PL011 UART.
- v0.2: Interactive shell (help, version, echo, clear).
- v0.3: Read the ARM generic timer (uptime).
- v0.4: Receive periodic timer interrupts through the GIC (ticks).
- v0.5: 4 KiB page allocation and free from a **reserved, kernel-owned 256 KiB pool** (meminfo, memtest).

## Building on macOS (Apple Silicon)

Requires Homebrew `llvm` and `lld`.

```sh
./build.sh
file kernel.elf
ls -lh kernel8.img
```

To boot: copy `kernel8.img` to the FAT32 `MYOS` partition. Keep the existing Raspberry Pi 4 firmware and `config.txt` configuration from v0.4.

Use a 3.3V USB-UART cable connected to Raspberry Pi GPIO14 TX, GPIO15 RX and GND. Never connect the cable's 5V power wire. Open `screen /dev/cu.usbserial-0001 115200` on the Mac (adjust port as necessary), then power on the Pi.

## New commands

- `meminfo`: show available/free/used pages *in the 256 KiB managed pool*, not all device RAM.
- `memtest`: allocate two pages, check alignment, write/read 4 KiB per page, test freeing and reuse, and report PASS/FAIL.

## Safety and scope

The allocator only handles memory reserved in `.bss` by the linker and zero-initialized in `start.S`. It deliberately does **not** yet manage all available physical RAM, interpret Device Tree reserved ranges, provide dynamic heap allocation, enable MMU, or support concurrent calls from multiple cores/interrupt handlers. These are later steps.

The Raspberry Pi firmware loads `kernel8.img` to address `0x80000`. `start.S` initializes `.bss`, enters EL1, and uses an explicit 16 KiB stack. Existing timer IRQ functionality remains enabled.
