SF-8000 on-screen menu (CVBasic, https://github.com/nanochess/CVBasic)

Build:
  python3 make_font.py        (menu_font.bas: inverted font for the highlighted row)
  python3 make_splash.py      (splash.bas: splash screen bitmap, needs Pillow)
  cvbasic --sg1000 menu.bas menu.asm
  gasm80 menu.asm -o menu.rom
then convert menu.rom into firmware/arduino/SF8000/menu_rom.h (C array).

cvbasic_prologue.asm is the one from CVBasic 0.9.2 with the initial VDP wait cut
from ~1 s to ~0.1 s (the menu starts with the console already powered on).

Firmware protocol: see the header of menu.bas and src/sf7k_menu.h.
Byte $7FE0 of the ROM: the firmware sets it to 1 at power-on to show the splash screen.
