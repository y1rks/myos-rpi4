# MyOS — Raspberry Pi 4 bare-metal kernel (v0.6)

v0.1–v0.5: PL011 UART, command shell, uptime, periodic timer IRQ through GIC-400, and a 64-page / 256 KiB reserved-memory allocator.

v0.6 adds the EL1 stage-1 MMU, using an **identity map** for the **1 GiB Raspberry Pi 4 Model B**:

- `0x00000000–0x3FFFFFFF` → Normal memory, **1 GiB L1 block**.
- `0xFE000000–0xFFFFFFFF` → Device-nGnRnE, **16 × 2 MiB L2 blocks**.
- All other VAs are unmapped.
- Uses the 4 KiB translation granule and one table each at levels L1 and L2.
- Enables **SCTLR_EL1.M only** (caches remain disabled during this learning stage).
- Deliberately does not allocate the full RAM, use the firmware/GPU reservation, support larger RAM models, or implement per-process virtual memory.

The existing v0.5 `memory.c` still allocates from its own explicitly reserved 256 KiB pool; `meminfo` is about that pool only.

## Build

On Apple Silicon with Homebrew `llvm` and `lld`:

```sh
./build.sh
file kernel.elf
```

## Boot (real hardware only)

- First complete and commit v0.5 (including tag `v0.5`), so you can roll back if needed.
- Keep the previous v0.4+ Raspberry Pi boot firmware and config settings, including `enable_gic=1`, `enable_uart=1`, `dtoverlay=disable-bt`, and `init_uart_clock=48000000`. **Do not change `config.txt` for v0.6.**
- Power off the Raspberry Pi, mount the `MYOS` microSD on your Mac, copy the new `kernel8.img`, and eject it.
- Connect a **3.3V** USB-UART cable to GPIO14 TX (physical pin 8), GPIO15 RX (physical pin 10), and ground (physical pin 6). Never connect the 5V power wire.
- Open `screen /dev/cu.usbserial-0001 115200` (substitute your actual port) and power on the Raspberry Pi.

Boot logs should show `[mmu] enabling identity map...` followed by `[mmu] identity mapping enabled`. If only the first prints, investigate TCR/MAIR/table descriptors and address mapping.

## Test

```text
myos> mmuinfo
myos> memtest
myos> meminfo
myos> uptime
myos> ticks
```

Expect `MMU: enabled`, `Page allocator self-test: PASS`, unchanged 64-page pool counts, and an increasing `ticks` value.

## Notes

- This is a carefully scoped **learning demo**, not a production memory subsystem or an isolation/security boundary. All execution remains EL1.
- The MMU mapping deliberately includes low 1 GiB addresses, but it does **not** mean all 1 GiB is safe to allocate. GPU, firmware, device-tree and other reserved regions must still be respected.
- If it hangs at MMU activation, the previous `v0.5` Git state can be rebuilt and used to restore the SD card.
