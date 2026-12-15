	'
	' SF-8000 - on-screen menu to pick disks and cartridges from the microSD
	' (CVBasic, SG-1000/SC-3000 target: cvbasic --sg1000 menu.bas menu.asm)
	'
	' Based on the SD-1000 menu by Andrea Ottaviani.
	'
	' Exchange with the firmware (cartridge RAM, 16 KB at C000-FFFF):
	'   $E000  command to the firmware: 1 = page ($E001), 2 = open entry ($E002), 5 = parent folder
	'          the firmware sets it back to 0 when done (and the data below is ready)
	'   $E010  entries in this page (0-18)    $E011 page    $E012 total pages
	'   $E020  current path (30 characters)   $E040 status line (30 characters)
	'   $E100  18 rows x 32 characters, ready to show (icon in column 1, name from column 3)
	'   $7FE0  (in ROM) 1 = show the splash screen: the firmware sets it at power-on
	'   $7FE1  (in ROM) up to 13 characters after "SF-8000" in the title (author, firmware version; right-aligned), 0 = end
	'
	' Controls: joystick 1 (up/down, left/right = page, button 1 = open, button 2 = parent
	' folder) or keyboard (cursor keys, CR = open, HOME/CLR = parent folder).
	'
	ASM LD A,$92
	ASM OUT ($DF),A
	ASM LD A,$07
	ASM OUT ($DE),A

	IF PEEK($7FE0) = 1 THEN GOSUB splash		' MODE 0 is already set by CVBasic at start-up

	SCREEN DISABLE
	BORDER 4
	DEFINE CHAR 1,13,icons
	DEFINE COLOR 1,13,icon_colors
	DEFINE CHAR 128,128,rev_font		' inverted characters for the highlighted row
	DEFINE COLOR 129,13,icon_colors
	CLS
	' frame: 6 top-left, 7 top-right, 8 horizontal, 9 vertical, 10 bottom-left, 11 bottom-right,
	' 12 left T, 13 right T
	VPOKE $1800, 6
	FOR #c = 1 TO 30: VPOKE $1800 + #c, 8: VPOKE $1840 + #c, 8: VPOKE $1aa0 + #c, 8: NEXT #c
	VPOKE $181f, 7
	VPOKE $1840, 12: VPOKE $185f, 13
	VPOKE $1aa0, 12: VPOKE $1abf, 13
	FOR #c = 1 TO 22: VPOKE $1800 + #c * 32, 9: VPOKE $181f + #c * 32, 9: NEXT #c
	VPOKE $1840, 12: VPOKE $185f, 13
	VPOKE $1aa0, 12: VPOKE $1abf, 13
	VPOKE $1ae0, 10: VPOKE $1aff, 11
	' title: " SF-8000 " in the centre, and right-aligned the text the firmware puts at $7FE1
	' (e.g. " AO v.40 ", up to 13 characters, 0-terminated)
	PRINT AT 11, " SF-8000 "
	n = 0
	FOR #c = 0 TO 12
		IF PEEK($7FE1 + #c) = 0 THEN #c = 12 ELSE n = n + 1
	NEXT #c
	IF n > 0 THEN
		FOR #c = 0 TO n - 1
			VPOKE $181f - n + #c, PEEK($7FE1 + #c)
		NEXT #c
	END IF
	PRINT AT 737, "RET/1:Open <>:Page 2/HOME:Up "
	SCREEN ENABLE

	sel = 0
	oldsel = 0
	nent = 0
	POKE $E001, 0
	POKE $E000, 1		' ask for the first page

new_page:
	WHILE PEEK($E000) <> 0: WAIT: WEND
	nent = PEEK($E010)
	IF sel >= nent THEN sel = 0
	SCREEN DISABLE
	FOR #c = 0 TO 29: VPOKE $1821 + #c, PEEK($E020 + #c): NEXT #c
	FOR #c = 0 TO 17
		FOR #d = 1 TO 30: VPOKE $1860 + #c * 32 + #d, PEEK($E100 + #c * 32 + #d): NEXT #d
	NEXT #c
	FOR #c = 0 TO 29: VPOKE $1ac1 + #c, PEEK($E040 + #c): NEXT #c
	p = PEEK($E011) + 1
	q = PEEK($E012)
	PRINT AT 89, <2>p, "/", <2>q
	SCREEN ENABLE
	oldsel = 255
	GOSUB highlight

wait_key:
	WAIT
	GOSUB read_input
	IF k = 0 THEN GOTO wait_key
	SOUND 0, 120, 5
	WAIT
	SOUND 0, , 0
	IF k = 1 THEN IF sel > 0 THEN oldsel = sel: sel = sel - 1: GOSUB highlight
	IF k = 4 THEN IF sel + 1 < nent THEN oldsel = sel: sel = sel + 1: GOSUB highlight
	IF k = 8 THEN IF PEEK($E011) > 0 THEN POKE $E001, PEEK($E011) - 1: POKE $E000, 1: sel = 0: GOTO new_page
	IF k = 2 THEN IF PEEK($E011) + 1 < PEEK($E012) THEN POKE $E001, PEEK($E011) + 1: POKE $E000, 1: sel = 0: GOTO new_page
	IF k = 64 THEN IF nent > 0 THEN GOTO open_entry
	IF k = 128 THEN POKE $E000, 5: sel = 0: GOTO new_page
	GOTO wait_key

open_entry:
	POKE $E002, sel
	POKE $E000, 2
	PRINT AT 705, "Loading...                    "
	' for a folder the firmware prepares the new page; otherwise it restarts the console
	sel = 0
	GOTO new_page

	' highlight row sel (characters + 128) and restore oldsel
highlight: PROCEDURE
	IF oldsel < 18 THEN
		FOR #c = 1 TO 30
			#a = $1860 + oldsel * 32 + #c
			VPOKE #a, VPEEK(#a) AND $7F
		NEXT #c
	END IF
	IF nent > 0 THEN
		FOR #c = 1 TO 30
			#a = $1860 + sel * 32 + #c
			VPOKE #a, VPEEK(#a) OR $80
		NEXT #c
	END IF
	END

	' k = key pressed (once per press): 1 up, 2 right, 4 down, 8 left, 64 open, 128 parent; 0 none
read_input: PROCEDURE
	c = CONT1
	' SC-3000 keyboard (8255 rows 2, 4, 5, 6)
	OUT $DE, 2: r2 = INP($DC)
	OUT $DE, 4: r4 = INP($DC)
	OUT $DE, 5: r5 = INP($DC)
	OUT $DE, 6: r6 = INP($DC)
	OUT $DE, 7
	IF (r6 AND $40) = 0 THEN c = c OR 1
	IF (r4 AND $20) = 0 THEN c = c OR 4
	IF (r5 AND $20) = 0 THEN c = c OR 8
	IF (r6 AND $20) = 0 THEN c = c OR 2
	IF (r5 AND $40) = 0 THEN c = c OR 64
	IF (r2 AND $10) = 0 THEN c = c OR 128
	k = 0
	IF c <> 0 THEN
		IF c <> lastc THEN
			k = c
			rep = 0
		ELSE
			' held down: up/down repeat after half a second
			rep = rep + 1
			IF rep > 30 THEN IF (c AND 5) <> 0 THEN k = c: rep = 26
		END IF
	END IF
	lastc = c
	IF k AND 64 THEN k = 64
	IF k AND 128 THEN k = 128
	IF k AND 1 THEN k = 1
	IF k AND 4 THEN k = 4
	IF k AND 2 THEN k = 2
	IF k AND 8 THEN k = 8
	END

	' splash screen with the SD-1000 jingle; any key or button skips it.
	' MODE 0 is a Graphics II screen: with the name table set to 0-255 in each third it shows
	' a full bitmap, so there is no need for MODE 1 (switching modes clears the whole VRAM).
splash: PROCEDURE
	SCREEN DISABLE
	BORDER 1			' black border for the splash (the menu sets 4 again)
	DEFINE VRAM $0000, $1800, splash_bitmap
	DEFINE VRAM $2000, $1800, splash_color
	FOR #c = 0 TO 767: VPOKE $1800 + #c, #c AND 255: NEXT #c
	SCREEN ENABLE
	FOR a = 1 TO 2
		IF a = 1 THEN #c = 477 ELSE #c = 239
		SOUND 0, #c, 11
		SOUND 1, (#c + 1) / 2, 5
		SOUND 2, #c * 2, 8
		SOUND 3, 6000, 10
		FOR #d = 1 TO 30: WAIT: NEXT #d
	NEXT a
	SOUND 0, , 0: SOUND 1, , 0: SOUND 2, , 0: SOUND 3, , 0
	FOR #d = 1 TO 60
		WAIT
		GOSUB read_input
		IF k <> 0 THEN #d = 60
	NEXT #d
	' back to the normal font, white on transparent
	SCREEN DISABLE
	CLS
	DEFINE CHAR 32, 96, norm_font
	DEFINE COLOR 0, 128, white_colors
	DEFINE COLOR 128, 128, white_colors
	SCREEN ENABLE
	END

	' 1 folder, 2 floppy, 3 chip (cartridge), 4 SF-7000, 5 up arrow, 6-13 frame
icons:
	BITMAP "........"
	BITMAP "XXX....."
	BITMAP "XXXXXXXX"
	BITMAP "X......X"
	BITMAP "X......X"
	BITMAP "X......X"
	BITMAP "XXXXXXXX"
	BITMAP "........"

	BITMAP "XXXXXXX."
	BITMAP "X.XXX.XX"
	BITMAP "X.XXX..X"
	BITMAP "X......X"
	BITMAP "X.XXXX.X"
	BITMAP "X.X..X.X"
	BITMAP "XXXXXXXX"
	BITMAP "........"

	BITMAP ".X.X.X.."
	BITMAP "XXXXXXX."
	BITMAP ".X...X.."
	BITMAP "XX.X.XX."
	BITMAP ".X...X.."
	BITMAP "XXXXXXX."
	BITMAP ".X.X.X.."
	BITMAP "........"

	BITMAP "XXXXXXX."
	BITMAP "X.....X."
	BITMAP "X.....X."
	BITMAP "XXXXXXX."
	BITMAP "..XXX..."
	BITMAP "XXXXXXX."
	BITMAP "X.X.X.X."
	BITMAP "XXXXXXX."

	BITMAP "...X...."
	BITMAP "..XXX..."
	BITMAP ".XXXXX.."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...XXXX."
	BITMAP "........"
	BITMAP "........"

	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "...XXXXX"
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."

	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "XXXX...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."

	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "XXXXXXXX"
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"

	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."

	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...XXXXX"
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"

	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "XXXX...."
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"
	BITMAP "........"

	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...XXXXX"
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."

	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "XXXX...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."
	BITMAP "...X...."

icon_colors:
	DATA BYTE $a0,$a0,$a0,$a0,$a0,$a0,$a0,$a0	' yellow folder
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70	' cyan floppy
	DATA BYTE $30,$30,$30,$30,$30,$30,$30,$30	' green chip
	DATA BYTE $e0,$e0,$e0,$e0,$e0,$e0,$e0,$e0	' grey SF-7000
	DATA BYTE $f0,$f0,$f0,$f0,$f0,$f0,$f0,$f0	' white arrow
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70
	DATA BYTE $70,$70,$70,$70,$70,$70,$70,$70

	include "menu_font.bas"
	include "splash.bas"
