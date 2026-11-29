# MyOS — Raspberry Pi 4 bare-metal kernel (v0.8-dev)

v0.1–v0.5: PL011 UART, command shell, uptime, periodic timer IRQ through GIC-400, and a 64-page / 256 KiB reserved-memory allocator.

v0.6 adds the EL1 stage-1 MMU, using an **identity map** for the **1 GiB Raspberry Pi 4 Model B**:

- `0x00000000–0x3FFFFFFF` → Normal memory, **1 GiB L1 block**.
- `0xFE000000–0xFFFFFFFF` → Device-nGnRnE, **16 × 2 MiB L2 blocks**.
- v0.8-dev additionally maps `0xFD400000–0xFD5FFFFF` as Device-nGnRnE for the PCIe host registers.
- The xHCI bring-up build maps `0x600000000–0x6001FFFFF` as Device-nGnRnE for the VL805 register window.
- All other VAs are unmapped.
- Uses the 4 KiB translation granule and one table each at levels L1 and L2.
- Enables **SCTLR_EL1.M only** (caches remain disabled during this learning stage).
- Deliberately does not allocate the full RAM, use the firmware/GPU reservation, support larger RAM models, or implement per-process virtual memory.

The existing v0.5 `memory.c` still allocates from its own explicitly reserved 256 KiB pool; `meminfo` is about that pool only.

v0.7 adds `fbtest`. It requests a 640 × 480, 32-bit framebuffer from the VideoCore firmware through the property mailbox. It validates the returned mode and mapped buffer range, then uses the firmware's pitch and pixel order to draw red, green, and blue bars. The command prints the returned width, height, pitch, and pixel order on UART. A mailbox timeout returns control to the shell.

v0.8-dev adds a white `MYOS` label over the bars. Each character is a 5 × 7 bitmap drawn at 4× scale.
Use `fbtext <text>` to draw your own label over the bars. It supports letters, digits, and spaces. Lowercase is displayed as uppercase, and other printable characters appear as `?`. Text wraps at the right edge one character at a time. Drawing stops when the next line would extend below the screen.

The shell displays its prompt, typed characters, and output on HDMI as well as UART. It polls both USB-UART and a USB HID boot keyboard. The keyboard driver uses a US layout and supports a keyboard connected directly or through a single USB 2 high-speed hub, including the Pi 4's onboard hub. Connect the keyboard before boot. The HDMI console uses a 5 × 7 bitmap font at 2× scale, wraps long lines, and scrolls when it reaches the bottom. Lowercase letters appear as uppercase on HDMI. The graphics demos leave their image on screen. Run `clear` to restore the HDMI console after a demo.

## Build

On Apple Silicon with Homebrew `llvm` and `lld`:

```sh
./build.sh
file kernel.elf
```

## Boot (real hardware only)

- Start with the firmware and `config.txt` from the working v0.6 microSD, including `enable_gic=1`, `enable_uart=1`, `dtoverlay=disable-bt`, and `init_uart_clock=48000000`.
- Power off the Raspberry Pi, mount the `MYOS` microSD on your Mac, back up the v0.6 `kernel8.img`, copy the new `kernel8.img`, and eject the card.
- Connect the monitor to HDMI0 (the micro-HDMI port next to USB-C power) and select that input before powering on the Pi.
- Connect a **3.3V** USB-UART cable to GPIO14 TX (physical pin 8), GPIO15 RX (physical pin 10), and ground (physical pin 6). Never connect the 5V power wire.
- Open `screen /dev/cu.usbserial-0001 115200` (substitute your actual port) and power on the Raspberry Pi.

Boot logs should show `[mmu] enabling identity map...` followed by `[mmu] identity mapping enabled`. If only the first prints, investigate TCR/MAIR/table descriptors and address mapping.

Check for `USB keyboard: ready` and `MYOS>` on HDMI. Type `help` and `echo Hello` on the Pi's USB keyboard and verify the prompt, command, and result. Use Backspace while typing to check erasing. UART can also be used to enter commands and read the detailed USB initialization logs.

Run `usbinfo` from UART to check the PCIe link and downstream bus. It brings up the link if needed and prints the USB host controller's PCI ID and class code if configuration space is reachable. This is a controller discovery step for future USB keyboard input.

If no keyboard was detected at boot, run `usbstart` from UART with the keyboard attached. It prints a bitmap of connected root ports and retries keyboard discovery. After a transfer timeout, power-cycle before retrying.

## Test

```text
myos> fbtest
myos> fbtext Hello 123!
myos> fbtext ABCDEFGHIJKLMNOPQRSTUVWXYZ123
myos> mmuinfo
myos> memtest
myos> meminfo
myos> uptime
myos> ticks
```

After `fbtest`, expect three vertical bars on HDMI in left-to-right red, green, blue order, with white `MYOS` text in the upper left. The example `fbtext` command replaces the label with `HELLO 123?`. UART should report `color bars drawn`. If the screen stays blank, record the full `fbtest` output, including the `Mailbox=`, `Tags:`, and `Framebuffer:` lines if present. If it reports a mailbox response timeout, reboot before trying the command again.

At 640 pixels wide, the long example displays `ABCDEFGHIJKLMNOPQRSTUVWXYZ` on the first line and `123` on the second.

Expect `MMU: enabled`, `Page allocator self-test: PASS`, unchanged 64-page pool counts, and an increasing `ticks` value.

## Notes

- This is a carefully scoped **learning demo**, not a production memory subsystem or an isolation/security boundary. All execution remains EL1.
- The MMU mapping deliberately includes low 1 GiB addresses, but it does **not** mean all 1 GiB is safe to allocate. GPU, firmware, device-tree and other reserved regions must still be respected.
- If it hangs at MMU activation, the previous `v0.5` Git state can be rebuilt and used to restore the SD card.
