# SF-8000 shell (PCB v0.5)

Two-part shell in the style of the Sega SC-3000 / SG-1000 cartridges. Outer size, split line, PCB height and screw posts are the same as the SD-1000 shell: 108 x 82 x 21 mm, posts on the two Sega holes.

| File | What it is |
|---|---|
| `sf8000_bottom.stl` | back half. Print it as it is, with the back face on the bed. |
| `sf8000_top.stl` | front half, already turned upside down. Print it with the front face (text, display window) on the bed. |
| `make_shell.py` | parametric generator. Change the measures at the top and run `python make_shell.py` (needs numpy, scipy, scikit-image, pillow). |
| `preview_*.png` | views of the faces, the sides and the assembly |

Openings:
- OLED window;
- LEDs MOTOR / DISK (3.4 mm holes);
- USB-C of the WeAct module, in the closed end;
- microSD slot on the side, with a fingertip notch;
- slot for the serial connector J3.

Grip ribs on the other side, like the Sega shells. "SF-8000 / ULTIMATE CONTROL STATION" is engraved 0.6 mm deep on the front.

Assembly: the PCB rests at 7.7 mm on two side ledges and a front rib. The two posts go through the Sega holes of the PCB. The two screws go in from the back.

The front bosses take the twist of the screws without breaking off:
- flared base;
- four 1.6 mm gussets;
- a full-height rib down to the side wall.

They also take **brass heat-set inserts M2** (outer diameter about 3.5 mm, length 4 mm; hole 3.2 mm) with two **M2 x 12** flat-head screws (DIN 965 / ISO 10642). The back half has a 90° countersink, so the heads sit flush; set `COUNTERSUNK = False` for a flat recess for socket or button heads. The thread is in the brass, so the plastic does not wear at every opening. Push the inserts in with the soldering iron at about 220 °C, from the inside of the front half.

Without inserts, set `INSERT = False` for a 1.9 mm pilot hole for self-tapping screws.

Slicer: 4 perimeters, so the bosses come out practically solid.

The heights are worked out from the photo of the board:
- WeAct module on 2.5 mm spacers;
- OLED lying low on the PCB;
- LEDs standing up to about 9.5 mm.

If the mounted board differs, adjust `USB_Z`, `OLED_*` and `LED_D` in the script.
