# SF-8000 – Ultimate Control Station for SC-3000

Cartuccia per lo slot del Sega SC-3000 che emula il Sega SF-7000 (Super Control Station):
64 KB di RAM + IPL, controller floppy µPD765 con immagini su microSD, seriale 8251,
menu a video, modo cartuccia (ROM .sc/.sg/.rom/.bin) e rumore del floppy su buzzer.
Basata su un WeAct RP2350B.

<p align="center">
  <img src="docs/img/cartuccia_guscio.jpg" width="30%">
  <img src="docs/img/cartuccia_slot.jpg" width="40%">
</p>

## Funzioni
- emulazione completa dell'SF-7000: 64 KB di RAM + IPL, µPD765 con immagini `.sf7`/`.sf`/`.dsk` su microSD, seriale 8251, 8255;
- menu a video sull'SC-3000 (joystick o tastiera) per scegliere dischi e cartucce, con splash all'accensione;
- modo cartuccia: ROM `.sc`/`.sg`/`.rom`/`.bin` fino a 256 KB, mapper Sega, RAM come la SD-1000;
- tasti rapidi CTRL+SHIFT dalla tastiera dell'SC-3000, doppio RESET o joystick per tornare al menu;
- display OLED, LED, rumore del floppy su buzzer (come FlashFloppy), opzioni in `config.ini`.

## Immagini

| Menu a video | IPL dal floppy emulato | Disk BASIC pronto |
|---|---|---|
| <img src="docs/img/schermo_menu.jpg" width="300"> | <img src="docs/img/schermo_ipl.jpg" width="220"> | <img src="docs/img/schermo_diskbasic.jpg" width="220"> |

| Splash all'accensione | Cartuccia nel guscio | PCB v0.5 montato |
|---|---|---|
| <img src="firmware/menu/splash_preview.png" width="300"> | <img src="docs/img/cartuccia_oled.jpg" width="220"> | <img src="docs/img/pcb_v05.jpg" width="220"> |

| PCB v0.5: sbroglio | Guscio stampabile | Prototipo v0.4 nello slot |
|---|---|---|
| <img src="PCB/v0.5/SF-8000_v05_sbroglio.png" width="260"> | <img src="shell/preview_3d.png" width="300"> | <img src="docs/img/pcb_v04_oled.jpg" width="300"> |

## Contenuto
- `PCB/v0.5/` – PCB v0.5, la versione attuale: progetto KiCad, script di generazione (`script/`),
  Gerber e file di produzione JLCPCB (`jlcpcb/gerber`, `jlcpcb/production_files`: BOM, CPL, zip Gerber)
- `PCB/v0.4/` – PCB v0.4 (storico), con la stessa struttura
- `firmware/` – firmware Arduino (`firmware/arduino/SF8000`), moduli C portabili (`src/`),
  test e banco di prova su PC, menu CVBasic, strumenti (`tools/`), `config.ini` di esempio
- `shell/` – guscio stampabile 3D (`make_shell.py`, STL)
- `SF-8000_specifica.md` – specifica di progetto
- `docs/img/` – foto per questo README
