# SF-8000 – Ultimate Control Station for the Sega SC-3000

The SF-8000 is a cartridge for the **Sega SC-3000** that recreates the **Sega SF-7000 "Super Control Station"**: 64 KB of RAM with the IPL, the µPD765 floppy controller with a 3" drive, the 8251 serial port and the 8255. Disk images live on a microSD card. The same cartridge also runs SC-3000 / SG-1000 cartridge ROMs from the microSD and has its own on-screen menu.

Designed by Andrea Ottaviani, 2026. Inspired by the FEN by Fabio Della Libera and based on the author's SD-1000 cartridge; the on-screen menu is derived from the SD-1000 menu.

Everything is done by a single **WeAct RP2350B** module that answers the Z80 bus directly: there is no CPLD, no RAM chip and no real floppy controller on the board.

<p align="center">
  <img src="docs/img/cartuccia_guscio.jpg" width="30%">
  <img src="docs/img/cartuccia_slot.jpg" width="40%">
</p>

## Contents

- [Features](#features)
- [Gallery](#gallery)
- [Building the hardware](#building-the-hardware)
- [Flashing the firmware](#flashing-the-firmware)
- [Preparing the microSD](#preparing-the-microsd)
- [Using the cartridge](#using-the-cartridge)
- [config.ini reference](#configini-reference)
- [Disk images made with floader](#disk-images-made-with-floader)
- [Building the firmware yourself](#building-the-firmware-yourself)
- [Repository layout](#repository-layout)
- [Credits and licence](#credits-and-licence)

## Features

- **Full SF-7000 emulation**: 64 KB RAM + 8 KB IPL with the original ROM/RAM switching, µPD765 (non-DMA, as used by the SF-7000), 8255 and 8251. Disk BASIC and disk software boot as on the real unit.
- **Two floppy drives** with disk images on microSD: `.sf7` / `.sf` (read/write) and CPC `.dsk` (Standard and Extended, read only). Changes are written back to the card automatically.
- **On-screen menu** on the SC-3000, driven by joystick or keyboard, with folders, icons and a splash screen at power-on.
- **Cartridge mode**: runs `.sc`, `.sg`, `.rom` and `.bin` ROMs up to 256 KB, including the Sega mapper, and supplies the cartridge RAM games expect (like the SD-1000).
- **Hotkeys on the SC-3000 keyboard** (CTRL+SHIFT+key) to change disks, protect them, reset or open the menu while a program is running.
- **Serial port** (8251 on a 3.3 V TTL FTDI header) at any baud rate.
- **0.91" OLED display**, two LEDs and an optional **buzzer that plays the floppy drive sounds** (motor spin-up and head steps, like FlashFloppy).
- Error page on screen if the microSD is missing; the menu starts by itself when a card is inserted.
- No Sega code inside: the SF-7000 IPL is read from `ipl.rom` on the microSD.
- Printable **3D shell** in the style of the original Sega cartridges.

## Gallery

| On-screen menu | IPL loading from the emulated floppy | Disk BASIC ready |
|---|---|---|
| <img src="docs/img/schermo_menu.jpg" width="300"> | <img src="docs/img/schermo_ipl.jpg" width="220"> | <img src="docs/img/schermo_diskbasic.jpg" width="220"> |

| Power-on splash screen | Cartridge in its shell | PCB v0.5 assembled |
|---|---|---|
| <img src="firmware/menu/splash_preview.png" width="300"> | <img src="docs/img/cartuccia_oled.jpg" width="220"> | <img src="docs/img/pcb_v05.jpg" width="220"> |

| PCB v0.5 routing | Printable shell | v0.4 prototype in the slot |
|---|---|---|
| <img src="PCB/v0.5/SF-8000_v05_sbroglio.png" width="260"> | <img src="shell/preview_3d.png" width="300"> | <img src="docs/img/pcb_v04_oled.jpg" width="300"> |

## Building the hardware

### PCB

The current board is **PCB v0.5** in [`PCB/v0.5`](PCB/v0.5) The PCB was designed in KiCad. It is 72 mm wide, like the SD-1000, and fits the SC-3000 slot without sanding.

- Gerber files: `PCB/v0.5/jlcpcb/gerber` (zipped in `PCB/v0.5/jlcpcb/production_files/GERBER-SF-8000.zip`).
- SMD assembly at JLCPCB: `BOM-SF-8000.csv` and `CPL-SF-8000.csv` in the same folder. Order a standard 1.6 mm board.

`PCB/v0.4` is the first prototype and is kept only for reference: do not build it (its data lines D3–D7 are on GPIOs that are not 5 V tolerant, and its buttons end up inside the computer).

### Bill of materials

| Ref | Part | Notes |
|---|---|---|
| U1 | WeAct Studio **RP2350B** Core Board (16 MB) | mounted on 2.5 mm spacers / low headers: R1–R16 are under it |
| J4 | microSD socket Hirose DM3AT-SF-PEJM5 | SMD, assembled by JLCPCB |
| J2 | 0.91" OLED 128×32 I²C (SSD1306), 4 pins | mounted low on the board |
| D2, D3 | 3 mm LEDs (MOTOR, DISK) | standing, so they reach the holes of the shell |
| J3 | 1×6 right-angle pin header, 2.54 mm | serial port, optional |
| J5 | 2×6 pin header, 2.54 mm | expansion, optional (buzzer) |
| D1 | SS14 Schottky | stops the USB port from powering the SC-3000 |
| R1–R8 | 33 Ω 0805 | data bus series resistors |
| R9–R20, R25, R26 | 10 kΩ 0805 | |
| R23, R24 | 220 Ω 0805 | LEDs |
| R21, R22 | 4.7 kΩ | **do not fit** (the OLED has its own pull-ups) |
| C1 | 22 µF 10 V X5R 1206 | |
| C2, C5–C7 | 100 nF 0805 | |
| C3, C4 | 10 µF 0805 | |
| — | active buzzer 3–5 V | optional, between J5 **GP10** (+) and **GND** (−), no other parts needed |

### Connectors

**J3 – serial (FTDI order)**, seen from the adapter: `GND · CTS · NC · TXD · RXD · RTS`. Connect name to name (the silkscreen already shows the adapter side). 3.3 V TTL levels; the pins tolerate 5 V adapters. Do not connect the adapter's VCC.

**J5 – expansion**: `5V GND 3V3 GND GP9 GP10 GP40 GP41 GP42 GP43 SDA SCL`. GP10 is the buzzer output.

### Shell

The printable shell is in [`shell`](shell): `sf8000_top.stl` and `sf8000_bottom.stl`, generated by the parametric script `make_shell.py` (Python + numpy + scikit-image). It has the size and look of the SD-1000 / original Sega cartridges (108 × 82 × 21 mm), windows for the OLED, the LEDs, the USB-C port, the microSD and the serial header, and a "membrane" that hides the inside at the connector end.

- Print the top half with its outer (front) face on the bed.
- Two M2 heat-set inserts (Ø 3.2 × 4.5 mm) go into the two posts; close the shell with two **M2 × 12 countersunk** screws.

## Flashing the firmware

The ready-made firmware is [`firmware/arduino/SF8000_v41_pcb05.uf2`](firmware/arduino) (or the newest `SF8000_vXX_pcb05.uf2`).

**First time:** hold the **BOOT** button of the WeAct module, plug the USB-C cable into the PC and release it. A drive called `RP2350` appears: copy the `.uf2` file onto it. The module restarts by itself.

**Updates with the shell closed (Windows):** use [`firmware/tools/sf8000_flash.bat`](firmware/tools). Keep `sf8000_flash.bat` and `sf8000_flash.ps1` in the same folder, connect the cartridge by USB and drag the `.uf2` file onto `sf8000_flash.bat`. The script finds the cartridge's serial port, opens it at 1200 baud (which reboots the RP2350 into its bootloader), waits for the `RP2350` drive and copies the file. Close the Arduino Serial Monitor or any terminal first. You can also give the port by hand: `sf8000_flash.bat COM7 SF8000_v41_pcb05.uf2`.

The cartridge can be connected by USB while it is in the SC-3000: D1 prevents the USB from powering the computer.

## Preparing the microSD

Use a card formatted **FAT32**. Besides your disk images and ROMs you need the SF-7000 IPL (see [The IPL ROM](#the-ipl-rom)).

```
/                       root of the microSD
├── config.ini          options (see below) – optional
├── ipl.rom             SF-7000 IPL, 8192 bytes – needed for disks (see below)
├── last.txt            written by the cartridge: last disks / cartridge used
├── Disk BASIC.sf7      disk images and ROMs can stay in the root…
├── Games/              …or in any folder and subfolder
│   ├── GamesCart.sf7
│   └── Utilities/
└── Cartridges/
    ├── Flicky.sg
    └── BASIC Level III B.sc
```

### The IPL ROM

The SF-7000 boots from an 8 KB ROM, the **IPL** (Initial Program Loader). It is Sega software, so it is **not** included in this project: copy your own dump to the root of the microSD as **`ipl.rom`** (exactly 8192 bytes). A disassembly and technical notes are on SMS Power: [SF-7000 IPL](https://www.smspower.org/Development/SF-7000IPL).

Without `ipl.rom` the cartridge still works in cartridge mode: the menu shows "No ipl.rom: cartridges only" and disk images cannot be booted.

**Supported files**

| Extension | What it is | Notes |
|---|---|---|
| `.sf7`, `.sf` | SF-7000 disk image, raw: 40 tracks × 16 sectors × 256 bytes (160 KB), single sided | read and write |
| `.dsk` | CPC-style disk image (Standard or Extended DSK) | read only |
| `.sc`, `.sg`, `.rom`, `.bin` | SC-3000 / SG-1000 cartridge ROM, up to 256 KB | started in cartridge mode |

- Folders are shown first, then files, both in alphabetical order (case-insensitive). Up to 128 entries per folder; full paths up to about 190 characters.
- Hidden files (starting with `.`) and `System Volume Information` are skipped.
- To boot, the SF-7000 needs a **system disk** in drive 0 (for example Disk BASIC). If no disk was chosen before, the cartridge picks `default0` from `config.ini`, otherwise the first disk with "BASIC" in its name, otherwise the first system disk it finds.
- `ipl.rom`, `config.ini` and `last.txt` must be in the root. A sample `config.ini` with all options is in [`firmware/config.ini`](firmware/config.ini).

## Using the cartridge

Insert the cartridge with the SC-3000 **switched off**, then switch it on.

### Power-on

1. The splash screen appears for a moment, then the **on-screen menu**.
2. Pick a disk image: it goes into drive 0 and the SF-7000 IPL boots it (`IPL is loading…`).
3. Pick a ROM: it starts as a normal cartridge.

With `menu = 0` in `config.ini` the cartridge skips the menu and starts again with the last disks or the last cartridge.

Without a readable microSD the menu shows an error page ("microSD card not found or not readable"); insert a card and the menu starts by itself.

### On-screen menu

| Joystick 1 | Keyboard | Action |
|---|---|---|
| up / down | ↑ / ↓ | move the selection |
| left / right | ← / → | previous / next page |
| button 1 | CR (RETURN) | open: enter a folder, boot a disk or start a ROM |
| button 2 | HOME/CLR | go up to the parent folder |

Icons show the type of each entry: folder, floppy disk, chip (ROM), `..` (parent folder). Two special entries can appear at the top:

- **SF-7000: *disk name*** – go back to the SF-7000 and boot again the disk that is already in drive 0.
- **Last: *ROM name*** – start the last cartridge again with one key.

The top line shows the firmware version (`AO v.41`), the bottom line the current status.

### Hotkeys (SC-3000 keyboard)

While a program is running, hold **CTRL + SHIFT** and press:

| Key | Action |
|---|---|
| **M** | open the on-screen menu |
| **R** | reset the SF-7000 (reboots from the IPL) |
| **← / →** | browse the images of the current folder (shown on the OLED) |
| **CR** | insert the image shown on the OLED into the selected drive (enter a folder, go up on `..`) |
| **1 / 2** | select drive 0 / drive 1 for the next insert |
| **W** | toggle write protection of the selected drive |

The cartridge sees the keyboard only when the running program scans it (it listens to the keyboard reads on the bus), so hotkeys work in BASIC, in the IPL's "set SYSTEM-DISK and hit space key" prompt and in most games, but not while a program is loading. Disk BASIC uses FUNC for keywords, which is why the default modifiers are CTRL+SHIFT; `tasti = ctrl+func` or `ctrl+graph` changes them.

Example – booting a game disk that is not a system disk: boot Disk BASIC, then CTRL+SHIFT+→ until the game disk is on the OLED, CTRL+SHIFT+CR to insert it, and RUN/LOAD as usual. If the IPL stops on "set SYSTEM-DISK", choose a system disk with CTRL+SHIFT+→ and CR, then press space.

### Back to the menu

| From | How |
|---|---|
| SF-7000 (Disk BASIC, disk programs) | CTRL+SHIFT+M |
| a cartridge game | press the SC-3000 **RESET** key **twice** within 2.5 s (a single press is still the game's pause) |
| a game that reads the joystick | hold joystick 1 **down + both buttons** for 3 seconds |
| anywhere | press the **BOOT** button of the WeAct module (through the USB opening) |

Do not press the module's other button (KEY) with the SC-3000 switched on: it is connected to the address bus.

### Disks

- Writes go to the image in the cartridge's RAM and are saved to the microSD one second after the drive motor stops: wait a couple of seconds after the last disk access before switching off.
- `.dsk` images are always read only; `.sf7`/`.sf` images can be protected with CTRL+SHIFT+W.
- Drive 1 is available too: select it with CTRL+SHIFT+2, then insert an image.
- `last.txt` remembers the disks in both drives (and the last cartridge); it is updated only when you insert a disk or start a ROM.

### Cartridges

ROMs are mapped like a real cartridge at 0000h: small ROMs are mirrored, ROMs over 48 KB use the Sega mapper (FFFD–FFFF). The SC-3000's internal RAM is disabled by the cartridge slot wiring, so the SF-8000 supplies the RAM:

| ROM size | Cartridge RAM |
|---|---|
| up to 32 KB | 32 KB linear at 8000–FFFF (BASIC Level III A/B, The Castle, Safari Hunting…) |
| up to 48 KB | 16 KB at C000–FFFF |
| with the Sega mapper | 2 KB at C000–FFFF, mirrored like the internal RAM |

`cart_ram`, `cart_ram8000` and `cart_ram32k` in `config.ini` override this for single games. In cartridge mode the SF-7000 hardware (ports E0–EF) is switched off, so the computer sees only the cartridge.

### Serial port

The 8251 (ports E8h/E9h) is connected to J3. Use a 3.3 V USB-serial adapter (FTDI order, see above). The speed comes from `baud` in `config.ini` (default 9600), the format from the program: **Disk BASIC sets 8E2**, so either set your terminal to 8E2 or force `formato = 8N1`. `flusso = 1` enables CTS/RTS flow control.

### OLED, LEDs and buzzer

- **OLED**: the current folder, the disks in the drives, the image selected with the hotkeys and messages ("disk inserted", "write protected", errors).
- **LED DISK**: lights up on every floppy command.
- **LED MOTOR**: power indicator by default; with `led_motor = sd` it shows microSD accesses, with `led_motor = motor` the floppy motor.
- **Buzzer** (optional, on J5 GP10): a short rattle when the drive motor starts and a click for every head step, at the step rate set by the program. `buzzer = 2` adds a soft tick for every sector read or written; `buzzer = 0` turns it off.

## config.ini reference

One `key = value` per line in the root of the microSD; lines starting with `#` or `;` are comments; missing keys use the default. The key names are in Italian for compatibility with existing cards.

| Key | Values | Default | Meaning |
|---|---|---|---|
| `menu` | `1` / `0` | `1` | `1`: on-screen menu at power-on. `0`: start again from the last choice. |
| `default0` | file name or path | — | disk for drive 0 when `last.txt` does not name one |
| `default1` | file name or path | — | disk for drive 1 |
| `baud` | 50 … 921600 | `9600` | serial speed |
| `flusso` | `1` / `0` | `0` | hardware flow control CTS/RTS |
| `formato` | e.g. `8N1`, `8E2`, `7E1` | from the program | fixed serial format (bits, parity N/E/O, stop bits) |
| `led_motor` | `power` / `sd` / `motor` | `power` | what the MOTOR LED shows |
| `buzzer` | `0` / `1` / `2` | `1` | floppy sounds: off / motor + head steps / + a tick per sector |
| `buzzer_ms` | 1 … 10 | `5` | length of each step click in ms |
| `tasti` | `ctrl+shift` / `ctrl+func` / `ctrl+graph` | `ctrl+shift` | hotkey modifiers |
| `cart_ram8000` | `auto` / `0` / `1` | `auto` | 16 KB of RAM at 8000–BFFF: auto (ROMs up to 32 KB), never, always |
| `cart_ram` | 1 … 16 (KB) | automatic | RAM size at C000–FFFF, mirrored |
| `cart_ram32k` | names, comma separated | — | ROMs that get 32 KB of continuous RAM at 8000–FFFF; part of the name is enough |
| `oled` | 1 … 8 | `1` | only for other OLED modules: 1–4 = 32-line, 5–8 = 64-line multiplex |
| `oled_com` | `0x02` `0x12` `0x22` `0x32` | — | SSD1306 COM pins setting |
| `oled_flip` | `1` | — | rotate the OLED by 180° |

Example:

```ini
# SF-8000
menu = 1
default0 = Disk BASIC (Japan) (Rev 1) (SF-7000) (Program).sf
baud = 19200
formato = 8N1
buzzer = 1
```

## Disk images made with floader

Many SF-7000 disks in circulation were made with [floader](https://github.com/fabiodl/floader): they hold a memory snapshot of a cassette program, not files. Most of them were saved with BASIC stopped and the program unlinked, so after BOOT you only get "Ready" and RUN does nothing – on a real SF-7000 as well.

[`firmware/tools/floader_tool.py`](firmware/tools/floader_tool.py) (Python 3, no extra modules) checks and repairs them:

```
python floader_tool.py DISKS_FOLDER                               # classify every image (also subfolders)
python floader_tool.py --list game.sf7                            # print the BASIC listing
python floader_tool.py --fix --outdir FIXED_FOLDER DISKS_FOLDER   # repair the known fault, same folder tree
python floader_tool.py --extract DiskBASIC.sf -o out.sf7 game.sf7 # copy the BASIC programs onto a Disk BASIC disk
```

Only images with the known fault are touched; disks with their own boot code are left alone (`--all` copies them unchanged to the output folder too).

## Building the firmware yourself

Arduino IDE 2 (or `arduino-cli`) with the **Raspberry Pi Pico/RP2040/RP2350** core by Earle Philhower:

- board **WeAct Studio RP2350B Core Board**, CPU speed **250 MHz**, Optimize **-O2**;
- library **Adafruit SSD1306** (installs Adafruit GFX and BusIO);
- open `firmware/arduino/SF8000/SF8000.ino`; the PCB is selected with `SF8000_PCB` in `board.h` (5 by default).

```
arduino-cli compile -b rp2040:rp2040:weact_rp2350b:freq=250,opt=Optimize2 \
  --build-property "compiler.cpp.extra_flags=-DSF8000_PCB=5" \
  --build-property "compiler.c.extra_flags=-DSF8000_PCB=5" firmware/arduino/SF8000
```

The portable C modules in `firmware/src` (floppy controller, disk images, I/O, keyboard, cartridge, menu, boot choice) also build on a PC: `firmware/test` has unit tests (`make -f build.mk run`) and `firmware/host` a test bench that runs the real IPL on an emulated Z80 (`make -f build.mk`). The on-screen menu is written in [CVBasic](https://github.com/nanochess/CVBasic) (`firmware/menu/menu.bas`, see `firmware/menu/README.txt`). Technical details, timings and the full design history are in [`SF-8000_specifica.md`](SF-8000_specifica.md) (Italian).

## Repository layout

| Folder | Contents |
|---|---|
| [`PCB/v0.5`](PCB/v0.5) | current PCB: KiCad project, generation scripts (`script/`), Gerbers and JLCPCB files (`jlcpcb/`) |
| [`PCB/v0.4`](PCB/v0.4) | first prototype (reference only) |
| [`firmware/arduino`](firmware/arduino) | cartridge firmware (`SF8000/`), ready-made `.uf2`, slot diagnostic firmware (`SF8000_diag/`), bus timing test (`SF8000_test/`) |
| [`firmware/src`](firmware/src) | portable C modules shared by the firmware and the PC tools |
| [`firmware/menu`](firmware/menu) | on-screen menu (CVBasic), font, splash screen |
| [`firmware/host`](firmware/host), [`firmware/test`](firmware/test) | PC test bench and unit tests |
| [`firmware/tools`](firmware/tools) | Windows flasher, floader tool |
| [`shell`](shell) | printable shell: generator script, STL files, previews |
| [`docs/img`](docs/img) | photos used in this README |

## Credits and licence

Designed by **Andrea Ottaviani**, 2026. Inspired by the FEN by Fabio Della Libera and based on the author's [SD-1000](https://github.com/aotta/SD-1000) cartridge; the on-screen menu is derived from the SD-1000 menu.

- Z80 emulator core used by the PC test bench: [superzazu/z80](https://github.com/superzazu/z80), MIT licence (`firmware/third_party/z80/LICENSE`).
- The on-screen menu is compiled with [CVBasic](https://github.com/nanochess/CVBasic) by Óscar Toledo G.

This project is released under the [MIT licence](LICENSE).

No Sega software is included in this repository or in the `.uf2` files: the SF-7000 IPL and the disk images must come from your own dumps. SEGA, SC-3000, SG-1000 and SF-7000 are trademarks of Sega Corporation; this project is not affiliated with Sega.
