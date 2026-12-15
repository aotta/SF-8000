# SF-8000 – Ultimate Control Station for SC-3000

Cartuccia per lo slot del Sega SC-3000 che emula il Sega SF-7000 (Super Control Station):
64 KB di RAM + IPL, controller floppy µPD765 con immagini su microSD, seriale 8251,
menu a video, modo cartuccia (ROM .sc/.sg/.rom/.bin) e rumore del floppy su buzzer.
Basata su un WeAct RP2350B.

- `PCB/v0.5/` – PCB v0.5, la versione attuale: progetto KiCad, script di generazione (`script/`),
  Gerber e file di produzione JLCPCB (`jlcpcb/gerber`, `jlcpcb/production_files`: BOM, CPL, zip Gerber)
- `PCB/v0.4/` – PCB v0.4 (storico), con la stessa struttura
- `firmware/` – firmware Arduino (`firmware/arduino/SF8000`), moduli C portabili (`src/`),
  test e banco di prova su PC, menu CVBasic, strumenti (`tools/`), `config.ini` di esempio
- `shell/` – guscio stampabile 3D (`make_shell.py`, STL)
- `SF-8000_specifica.md` – specifica di progetto
