# SF-8000 – Ultimate Control Station for SC-3000 (firmware)

The SF-8000 is a cartridge for the Sega SC-3000 that recreates the SF-7000 "Super Control Station": 64 KB RAM + IPL, a µPD765 floppy controller with disk images on microSD, an 8251 serial port and a Centronics port. It can also run cartridge ROMs from the microSD and has an on-screen menu. It is built around a WeAct RP2350B module.

## Layout

| Folder / file | Contents |
|---|---|
| `arduino/SF8000/` | The cartridge firmware (Arduino sketch). `bus.cpp` = Z80 bus engine on core 1, `SF8000.ino` = everything else on core 0, `board.h` = pin map for PCB v0.4 / v0.5. |
| `src/` | Portable C modules, shared by the firmware and the PC test bench (copied into `arduino/SF8000/src`). |
| `src/fdc765.c/.h` | NEC µPD765 in non-DMA mode, as in the SF-7000: SPECIFY, SENSE DRIVE/INT STATUS, SEEK, RECALIBRATE, READ/WRITE DATA, READ ID, READ TRACK, FORMAT TRACK, TC from the 8255, "ready change" interrupts, write protection. |
| `src/sf7k_disk.c/.h` | Disk images in RAM: raw .sf7/.sf (40 tracks × 16 sectors × 256 bytes), CPC .dsk (Standard/Extended, read only), dirty-track tracking. |
| `src/sf7k_io.c/.h` | E0-EF I/O map: FDC (E0/E1), 8255 (E4-E7), 8251 (E8/E9), SF-8000 mailbox (EC-EF). |
| `src/sf7k_kbd.c/.h` | Hotkeys: snoops the SC-3000 keyboard scans on the bus and recognises CTRL+SHIFT+key. |
| `src/sf7k_cart.c/.h` | Cartridge mode: ROM mapping, Sega mapper, cartridge RAM, double-RESET detection. |
| `src/sf7k_menu.c/.h` | Data exchange with the on-screen menu (file list, commands). |
| `src/sf7k_boot.c/.h` | Image chosen at power-on (`last.txt`, then `config.ini`, then the system disk). |
| `menu/` | On-screen menu in CVBasic, font and splash generators (see `menu/README.txt`). |
| `host/` | PC test bench: emulated Z80 running the real IPL, reduced TMS9918, keyboard. |
| `test/` | Unit tests (FDC, boot choice, keyboard, cartridge, 8251) and `dump_disk`. |
| `third_party/z80/` | Z80 core by Nicolas Allemand (superzazu/z80), MIT licence. Test bench only. |

## Flashing

Hold BOOT on the WeAct module, plug in the USB cable and copy the `.uf2` that matches your PCB (`SF8000_v27_pcb04.uf2` or `SF8000_v27_pcb05.uf2`) to the RP2350 drive. A build for the wrong PCB does not work (for example "microSD not readable").

To build it yourself with the Arduino IDE (arduino-pico core):
- board *WeAct Studio RP2350B Core Board*, *CPU Speed* 250 MHz, *Optimize* -O2;
- library **Adafruit SSD1306** (installs Adafruit GFX and BusIO too);
- choose the PCB in `board.h` (`SF8000_PCB` 4 or 5) or pass `-DSF8000_PCB=5`.

`ipl_builtin.h` contains the SF-7000 IPL generated from your own dump: it is Sega software, keep it for personal use and do not redistribute it. If `ipl.rom` is on the microSD, that one is used.

## microSD (FAT32)

- `*.sf7`, `*.sf` (writable) and `*.dsk` (read only) disk images, also in subfolders;
- `*.rom`, `*.bin`, `*.sc`, `*.sg` cartridge ROMs;
- `ipl.rom` (optional, 8192 bytes);
- `config.ini` (optional), one `key = value` per line:

| Key | Meaning |
|---|---|
| `default0`, `default1` | image for drive 0 / 1 when `last.txt` has none (name or full path) |
| `menu` | `0` = boot straight into the last choice instead of the on-screen menu |
| `baud` | serial speed (default 9600) |
| `flusso` | `1` = use CTS/RTS flow control |
| `formato` | fixed serial format, e.g. `8N1`; without it the 8251 mode word decides (Disk BASIC uses 8E2) |
| `tasti` | hotkey modifiers: `ctrl+shift` (default), `ctrl+func`, `ctrl+graph` |
| `cart_ram8000` | RAM at 8000-BFFF for cartridges: `auto` (ROMs up to 32 KB), `0`, `1` |
| `cart_ram` | KB of RAM at C000-FFFF (default 2, mirrored) |
| `cart_ram32k` | ROM names that need 32 KB of linear RAM at 8000-FFFF (BASIC Level III B is recognised by name) |

`last.txt` is written by the cartridge.

## Using it

- **On-screen menu**: appears at power-on (with the splash screen), with a double press of the SC-3000 RESET key, with CTRL+SHIFT+M or with the BOOT button of the WeAct module. Joystick 1 or the arrow keys / CR / HOME. A disk boots the SF-7000 IPL; a ROM starts as a cartridge.
- **Hotkeys** (hold CTRL+SHIFT): R reset, ←/→ previous/next image, CR insert, W write protection, 1/2 select drive, M menu. They work while the running program scans the keyboard.
- **OLED**: selected drive (WP, MOT), image, status, other drive or messages.
- **Serial**: 8251 on the J3 connector, TTL 3.3 V. Pins are printed in the USB Serial Monitor at start-up.
- **USB Serial Monitor** (115200 baud): statistics every 5 s; commands `s` screen, `i` I/O trace, `k` keyboard, `r` reset.

## PC test bench

```
cd host && make -f build.mk
./sf7k_host "<IPL>" "<disk or folder>" [seconds] [-v] [-c sec key] [-r rom] [-M menu.rom dir]
cd test && make -f build.mk run
```
