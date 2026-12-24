# SF-8000 – Ultimate Control Station for SC-3000
Cartuccia emulatore SF-7000 per Sega SC-3000.
Specifica di progetto v1.6 – 13 novembre 2026 (firmware funzionante sull'SC-3000 con seriale 8251, cartucce e menu a video; PCB v0.5 montato e funzionante (23/11/2026), firmware v33 per v0.4 e v0.5)

## 1. Obiettivo
Una sola scheda che entra nello slot cartuccia dell'SC-3000 (stesso connettore/guscio della SF-7326) ed emula in hardware/firmware l'intero SF-7000:
- 64 KB di RAM sull'intero spazio di indirizzamento + IPL ROM (8 KB) commutabile;
- controller floppy µPD765 + drive 3" con immagini `.sf7` su microSD;
- porta seriale 8251 (TTL 3,3 V, opzionale RS-232 come sull'SF-7017);
- menu su schermo dell'SC-3000 per scegliere i dischi (e, volendo, funzione multicart tipo SD-1000).

Riferimento funzionale: FEN di Fabio Della Libera (SD FAT32, `ipl.rom` in root, `XY.sf7`, 3 tasti PREV/ACT/NEXT + RESET, LED MOTOR/RECV/SEND, display, seriale 6 pin TTL).

## 2. Punto di partenza: cosa riusiamo dai tuoi progetti
| Progetto | Cosa contiene | Cosa ne prendiamo |
|---|---|---|
| SF-7326 | adattatore slot → cavo 34 pin, buffer 74LS244/367, pull-up 2K2 su D0-D7 | footprint `SC3000_EDGE`, simbolo `SC3000.kicad_sym`, forma PCB/guscio, gestione pin CSCN4/CSRAM |
| SF-7017 | SF-7000 "moderno": 8255, 9266 (FDC), 8251, 27C64, UM61512 (64 KB), MAX232, DB9, logica 74LS139/00/04/32 | mappa I/O e logica di selezione ROM/RAM (`equations.txt`) → diventano firmware; sezione seriale MAX232/DB9 (→ MAX3232) |
| sf7000-main | replica fedele SF-7000 (µPD765, SED9420, 4164 ×8, 8255, 8251) | riferimento per bit della porta C dell'8255, segnali FDD e comportamento originale |

Tutta la logica TTL, i tre chip periferici, SRAM, EPROM e FDC vengono sostituiti da **un solo microcontrollore RP2350B**.

## 3. Architettura scelta: RP2350B "single chip"
Motivi:
- **48 GPIO** (l'RP2040 del SD-1000 ne ha 30: non bastano per bus completo + SD + seriale + UI).
- **GPIO tolleranti 5 V** (con IOVDD alimentato), **ma solo quelli digitali**: i GPIO 40-47 dell'RP2350B sono anche ingressi ADC, hanno un diodo verso IOVDD e **non** tollerano i 5 V. Le uscite a 3,3 V superano VIH = 2,0 V del bus TTL.
- **520 KB di SRAM interna**: ci stanno 2 mappe da 64 KB + l'intera immagine disco (160 KB) → l'emulazione FDC non tocca mai la SD nel percorso critico.
- **3 blocchi PIO** (12 state machine) + DMA: stessa tecnica che già usi nel SD-1000, ma con lettura *e* scrittura.

Modulo scelto: **WeAct RP2350B Core Board** (41×41 mm, tutti i 48 GPIO su 2 strip da 30 pin, 16 MB flash, USB-C, footprint PSRAM). Il modulo ha il tasto utente su GP23 e il LED su GP25, entrambi con resistenze da 5k1: sul bus sono carichi trascurabili (vedi §4).

### Schema a blocchi
```
 SC-3000 slot ──A0..A15──────────────┐
             ──D0..D7 (33Ω)──────────┤        ┌── microSD (SPI0)
             ──/MEMR /MEMW /IOR /IOW─┤ RP2350B├── UART1 → header TTL 6p / MAX3232 + DB9
             ──/WREQ(=/MREQ)─────────┤        ├── I2C1 → OLED 128×32 (+ MCP23017 Centronics opz.)
             ──+5V → Schottky → 5V────┘        ├── 3 tasti PREV / ACT / NEXT (+ RESET emulazione)
                                              └── LED MOTOR / RECV / SEND
```

## 4. Mappa GPIO (PCB v0.2) – PIO con GPIOBASE = 16, bus in GPIO16-44
Assegnazione scelta in base alla posizione dei pin sul WeAct (USB in alto): strobe e A0-A3 in fondo alla colonna sinistra, vicino alle dita di sinistra; A4-A15 e D0-D7 sulla colonna destra, sopra le dita dei dati.

| GPIO | Segnale | Note |
|---|---|---|
| 0-3 | SPI0 MISO/CS/SCK/MOSI | microSD (colonna sinistra in alto, accanto alla SD), pull-up 10k |
| 4 | SD card detect | pull-up 10k |
| 5 | EXP | su J3 |
| 6-7 | LED MOTOR / DISK | 1k in serie |
| 8-11 | UART1 TX/RX/CTS/RTS | su J3, per l'8251 (scheda seriale futura) |
| 12-15 | PREV / ACT / NEXT / RESET | tasti verso GND, pull-up interne |
| 16-20 | /MEMR /MEMW /IOR /IOW /WREQ | dentro la finestra PIO (wait/jmp pin) |
| 21-36 | A0-A15 | contigui → `in pins, 16` e indice DMA |
| 37-44 | D0-D7 | contigui → `out pins, 8`; serie 33 Ω (R1-R8), pull-up 10k a +5 V (R9-R16); ogni coppia 33 Ω + 10k è sotto il modulo vicino al suo GPIO |
| 45 | EXP | su J3 |
| 46-47 | I2C1 SDA/SCL | OLED 0,91" + J3 |

Il firmware deve impostare `pio_set_gpio_base(pio, 16)` (RP2350B) prima di caricare i programmi del bus. Sul WeAct il tasto KEY è su GP23 (= A2, pull-up 5k1) e il LED su GP25 (= A4, 5k1): carichi trascurabili, basta non premere KEY con l'SC-3000 acceso. GP0 ha una pull-up 10k (CS PSRAM non montata): va bene per MISO.

Il 74LVC245 opzionale è stato tolto: i GPIO dell'RP2350 tollerano i 5 V e la serie da 33 Ω limita i transitori.

**Errore del PCB v0.4:** D3-D7 sono sui GPIO 40-44, che sono pin ADC e non tollerano i 5 V. Ogni volta che il bus sale oltre ~3,8 V, la corrente passa nel diodo verso IOVDD:
- a riposo, dalle pull-up da 10k, ~0,1 mA;
- quando un chip dell'SC-3000 pilota la linea alta, qualche mA, limitato solo dai 33 Ω.

La prova sul PCB v0.4 si fa così, accettando il rischio. Le correzioni possibili:
1. R4, R6 e R8 (D3, D5, D7) sono fuori dal modulo e si possono portare a 1 kΩ. R5 e R7 (D4, D6) sono sotto il modulo saldato.
2. Nella revisione successiva D3-D7 vanno su GPIO solo digitali (0-39). I GPIO 40-47 vanno usati solo per segnali a 3,3 V (I2C, LED, pulsanti).

## 4bis. Mappa GPIO del PCB v0.5
Tutti i segnali a 5 V sono su GPIO solo digitali (0-39); i GPIO 40-47, non tolleranti ai 5 V, hanno solo segnali a 3,3 V.

| GPIO | Segnale | Note |
|---|---|---|
| 0-3 | UART0 TX / RX / CTS / RTS | J3 seriale (FTDI); i pin reggono anche adattatori a 5 V |
| 4-8 | /MEMR /MEMW /IOR /IOW /WREQ | strobe |
| 9, 10 | EXP | J5 |
| 11 | SD card detect | |
| 12-15 | SPI1 MISO / CS / SCK / MOSI | microSD |
| 16-31 | A0-A15 | indirizzo = `gpio_in >> 16` |
| 32-39 | D0-D7 | bit 0-7 di `gpio_hi`; serie 33 Ω + pull-up 10k (R1-R16 sotto il modulo, una riga per linea) |
| 40-43 | EXP | J5 |
| 44, 45 | LED MOTOR / DISK | 220 Ω |
| 46, 47 | I2C1 SDA / SCL | OLED e J5 |

Disposizione v0.5 (cartella `SF-8000/v0.5`): larga 72,0 mm come la SD-1000; niente pulsanti (bastano CTRL+SHIFT); OLED in alto a sinistra (stesso orientamento della v0.4); modulo WeAct spostato di 5,7 mm a sinistra; microSD sul lato destro, inseribile dal bordo destro, subito sotto la seriale; J3 seriale 1×6 a 90° sul bordo destro in alto, ordine FTDI visto dall'adattatore (GND CTS NC TXD RXD RTS, in serigrafia: si collega nome con nome); LED in alto a destra; J5 di espansione 2×6 al centro sopra la linea dei 45 mm, con serigrafia (5V GND 3V3 GND GP9 GP10 GP40 GP41 GP42 GP43 SDA SCL). Sbroglio con Freerouting 1.9; i piani di massa si riempiono in KiCad (tasto B).

## 5. Mappe di memoria e I/O emulate
**Memoria (Z80 0000-FFFF)**
- Dopo reset: PPI PC6 (ROMSEL) = 0 → 0000-3FFF = IPL 8 KB (mirror), 4000-FFFF = RAM.
- ROMSEL = 1 → 0000-FFFF = RAM 64 KB.
- Le scritture vanno sempre in RAM (anche sotto la ROM).
- Lato firmware: due tabelle da 64 KB allineate (`map_ipl`, `map_ram`); il DMA legge da `base | addr`. Cambiare ROMSEL = cambiare `base`. Le scritture ≥4000h si fanno su entrambe le tabelle (due store, banale per il core).
- RAM interna dell'SC-3000: pin B3 (/DSRAM) a +5 V come sulla SF-7326; B4 (/CEROM2) non collegato.

**I/O** (decodifica come nel tuo SF-7017, 74LS139 → firmware)
| Porta | Dispositivo |
|---|---|
| E0h / E1h | µPD765: MSR / Data |
| E4h-E7h | 8255 (bit verificati sul PCB SF-7017): PA0 FDC INT, PA1 BUSY, PA2 INDEX; PB0-7 dati Centronics; PC0 INUSE, PC1 /MOTOR, PC2 TC, PC3 RESET FDC, PC5 READY, PC6 /ROMSEL (0 = IPL), PC7 /STROBE; CTRL |
| E8h / E9h | 8251: Data / Control-Status |
| ECh-EFh | **nuovo** mailbox firmware (menu, cambio disco, reset): libero, sull'SF-7017 è l'uscita Y3 non usata del 74LS139 |

Il bus si pilota **solo** per le porte E0-EF: per tutte le altre (VDP, PSG, tastiera) i pin dati restano in alta impedenza.

## 6. Budget di temporizzazione (Z80 3,58 MHz, T = 279 ns, nessun clock sullo slot)
| Ciclo | Finestra da strobe a campionamento | Obiettivo risposta |
|---|---|---|
| Lettura memoria / M1 | ≈ 1,5 T − setup ≈ 380 ns | < 150 ns |
| Lettura I/O (wait automatico) | ≈ 2,5 T ≈ 650 ns | < 250 ns |
| Scrittura memoria/I/O | dati validi prima del fronte di discesa | cattura sul fronte di salita |

Con RP2350 a 250-300 MHz: PIO rileva /MEMR, preleva A0-A15, 2 trasferimenti DMA (indirizzo → dato) e pilota D0-D7 in ~60-100 ns. È la stessa catena del SD-1000/PicoCart: già dimostrata sull'SC-3000.

## 7. Firmware
**Core 1 – motore di bus (tempo reale, nessuna interruzione)**
- PIO0 SM0: lettura memoria → DMA lookup → uscita dati, rilascio su /MEMR alto.
- PIO0 SM1: scrittura memoria → FIFO (indirizzo+dato) → store in RAM.
- PIO0 SM2: lettura I/O → core1 decide (porta nostra? dato) → PIO pilota o resta in hi-Z.
- PIO0 SM3: scrittura I/O → registri periferiche emulate.
- Macchine a stati: 8255 (mode word + BSR su porta C), µPD765, 8251.

**Core 0 – servizi**
- FatFs su microSD (FAT32, come FEN): `ipl.rom`, `XY.sf7`, `disklist.txt`, `config.ini`.
- Caricamento immagine disco intera in RAM; scrittura sui settori → flag dirty → flush su SD dopo spegnimento motore / 1 s di inattività.
- UART1 (GP8-11) per la seriale; OLED (numero/nome disco, WP, motore); tasti; LED.
- Menu Z80 servito come "ROM" all'accensione (scritto in CVBasic o asm), comunica via mailbox ECh-EFh.

**µPD765 emulato (modalità non-DMA, come usato dall'SF-7000)**
- Comandi: Specify, Recalibrate, Seek, Sense Interrupt Status, Sense Drive Status, Read Data, Write Data, Read ID, Format Track (+ Invalid).
- MSR con RQM/DIO/EXM/CB coerenti; fase risultato con ST0-ST3; terminazione con TC (PPI PC2) o fine traccia.
- INDEX: impulso ogni 200 ms (300 rpm) su PA2 a motore acceso; INT su PA0.
- Formato `.sf7`: raw 40 tracce × 16 settori × 256 byte = 160 KB, 1 faccia. Drive 0 in RAM; drive 1 opzionale (in RAM se c'è spazio, altrimenti da SD).
- Protezione scrittura da menu/tasto ACT (come il "WRITE PROTECTED" del FEN).

**8251 emulato**
- Mode word / command word / reset interno; status TxRDY, RxRDY, TxEMPTY, DSR; dati ↔ UART1 con FIFO.
- Il baud dell'SF-7000 originale dipende dai DIP switch: qui da `config.ini` / menu (300-9600 + valore libero, come FEN).

**Avvio e RESET senza pin di reset sullo slot**
1. All'accensione, finché l'RP2350 non è pronto, il bus dati è in hi-Z con pull-up → lo Z80 legge FFh = `RST 38h` in loop (innocuo).
2. Il firmware parte servendo una mappa "stub" tutta FFh con, a 0038h, `DI / OUT (EFh),A / JP 0000h`.
3. L'`OUT` segnala al firmware di passare alla mappa IPL (o al menu): il `JP 0000h` esegue il vero IPL.
4. Il tasto **RESET** della cartuccia rimette la mappa stub: alla prima fetch lo Z80 esegue `RST 38h` → stessa sequenza. Reset completo via software, senza toccare l'SC-3000.

## 8. Alimentazione e parte elettrica
- +5 V dallo slot (B1, B2) → D1 SS14 (Schottky SMA) → pin "5V" del WeAct. Il pin 5V del modulo è collegato al VBUS dell'USB: senza D1 l'USB alimenterebbe l'SC-3000.
- C1 22 µF ceramico 1206 + C2 100 nF sullo slot (tutto SMD basso: nella fascia vicina al pettine nessun componente alto, per non intralciare l'inserimento nello slot e nel guscio), C3 10 µF sul 5 V del modulo, C4/C5/C6/C7 sul 3,3 V (SD, OLED, modulo).
- Il 3,3 V per SD e OLED viene dal regolatore del WeAct (ME6217, 300 mA). Consumo atteso < 120 mA.
- Bus dati: serie 33 Ω + pull-up 10k a +5 V (servono per il trucco RST 38h all'accensione).
- Seriale e Centronics rimandate: tutti i segnali sono già su J3 (2×6) per una scheda figlia.

## 9. Distinta base PCB v0.4
| Rif. | Qtà | Componente |
|---|---|---|
| U1 | 1 | WeAct RP2350B Core Board 16 MB, rialzato di almeno 2,5 mm (strip maschio standard o femmina) perché sotto ci sono R1-R16 |
| J1 | – | pettine SC-3000 sul PCB (footprint dalla SF-7326) |
| J2 | 1 | strip 1×4 per OLED 0,91" I2C 128×32 SSD1306 (AliExpress 1005012363126222): verticale sul lato destro, pin in basso da sinistra SDA-SCL-VCC-GND |
| J3 | 1 | strip 2×6 (opzionale) |
| J4 | 1 | microSD Hirose DM3AT-SF-PEJM5 |
| SW1-SW4 | 4 | tasti 6×6 THT, blocco 2×2 a destra sotto il foro (altezza scelta in base al guscio) |
| D1 | 1 | SS14 (SMA) |
| D2, D3 | 2 | LED 3 mm |
| R1-R8 | 8 | 33 Ω 0805 |
| R9-R20, R25, R26 | 14 | 10k 0805 |
| R21, R22 | – | 4k7 0805, non montate (l'OLED ha già le pull-up) |
| R23, R24 | 2 | 1k 0805 |
| C1 | 1 | 22 µF 10 V X5R 1206 |
| C2, C5, C6, C7 | 4 | 100 nF 0805 |
| C3, C4 | 2 | 10 µF 0805 |

Contorno: quello della SF-7326 allungato in alto (73 × 104 mm, bordo superiore a y = 20), stessi fori per le colonnine del guscio. Disposizione pensata per la vista con la cartuccia inserita di lato: modulo WeAct in alto al centro con l'USB-C sul bordo superiore; microSD sul lato sinistro (inseribile dal bordo sinistro) con le pull-up, LED e J3 sotto; OLED verticale sul lato destro (pin in basso, da sinistra SDA-SCL-VCC-GND); tasti 2×2 a destra sotto il foro. Le 8 coppie 33 Ω + 10k del bus dati sono sotto il modulo, vicino ai pin GP37-44 (l'ingombro del modulo è limitato alle due file di pin). Alimentazione (C1, C2, D1, C3) in basso a sinistra; il resto sotto i fori è libero per le piste. Pettine con pad ovali di aggancio sopra ogni dito e aree vietate: via/rame vietati da y 107,5, anche le piste da y 112,9. Zone di GND su entrambe le facce con via di cucitura, aggiunte dopo lo sbroglio (Freerouting 1.9).

## 10. Piano di lavoro
1. **PCB v0.4** (cartella SF-8000): sbrogliato, DRC superato, ordinato a JLCPCB con SMD montati (DNP esclusi). Primo firmware sull'hardware: solo 64 KB di RAM + IPL → l'IPL deve partire e chiedere il disco.
2. **8255 + µPD765** con un `.sf7` in flash interna → boot da disco di sistema. *(Logica già verificata su PC, vedi §11.)*
3. **SD + FatFs**, menu, tasti rapidi da tastiera, OLED, write-back.
4. **8251** + test con terminale.
5. Guscio stampato 3D con finestra OLED, tasti, LED, fessure per USB-C e microSD.
6. Opzionale: modalità multicart (ROM `.sc/.sg` da SD come SD-1000/FEN), Centronics via MCP23017.

## 11. Stato firmware (cartella `SF-8000/firmware`)
Sono pronti e verificati su PC, con l'IPL originale e una CPU Z80 emulata, i moduli portabili in C:
- `sf7k_disk`: immagini .sf7/.sf grezze e .dsk CPC (Standard ed Extended), con tracce sporche;
- `fdc765`: µPD765 non-DMA;
- `sf7k_io`: 8255, 8251 e mailbox E0-EF.

I boot di prova, tutti senza errori FDC:
- Disk BASIC 1.1p;
- Disk BASIC 1.0p da .dsk;
- GamesCart;
- checkers (BASIC Level 3).

Anche i test unitari di scrittura, formattazione, protezione e settore inesistente sono superati.

Dettaglio importante: l'IPL dà TC dopo l'ultimo byte di ogni settore. Per questo il FDC emulato tiene CB|EXM senza RQM per qualche lettura di stato (finestra CRC) prima di passare al settore successivo.

**Firmware della cartuccia** (`firmware/arduino/SF8000`, Arduino IDE con il core Philhower 6.3.2, WeAct RP2350B a 250 MHz, compilato senza avvisi). Al posto di PIO e DMA si usa il **core 1 in polling sui registri SIO**:
- legge `gpio_in` e `gpio_hi_in`, ricava A0-A15 e pilota D0-D7 con `gpio_hi_set/clr` e `gpio_hi_oe_set/clr`;
- tutto il codice che il core 1 esegue durante i cicli di bus è in RAM, verificato nel binario: nessuna chiamata verso la flash, salvo le funzioni di reset, che girano mentre lo Z80 legge FFh;
- per una lettura di memoria servono circa 15 istruzioni dallo strobe al dato.

I vincoli di tempo sono questi:
- una lettura E0-EF deve rispondere entro ~350 ns;
- una scrittura E0-EF viene elaborata durante il ciclo stesso e deve finire prima della lettura di memoria successiva (~450 ns).

Lo sketch `SF8000_test` misura questi tempi sul chip vero.

Il core 0 gestisce:
- la microSD con SDFS (`ipl.rom`, immagini, `last.txt`, `config.ini`);
- i `.dsk` convertiti a tracce in fase di caricamento e montati in sola lettura;
- la riscrittura delle tracce modificate 1 s dopo lo spegnimento del motore;
- l'OLED (Adafruit SSD1306 su I2C1, GPIO 46/47);
- i LED;
- i pulsanti opzionali su GPIO 12-15;
- le statistiche sul Monitor seriale.

All'avvio il bus parte in "attesa": lo Z80 legge FFh, cioè RST 38h. Quando la SD è pronta si passa allo stub di 0038h: dopo `OUT (EFh),A` e `JP 0000h` parte l'IPL.

**Seriale 8251 (firmware v18-v19, provata sull'hardware: SERTEST e DISKXFER fino a 19200 baud).** Le porte E8h/E9h vanno alla UART1:
- collegamenti su J3: pin 7 TX (GPIO 8), pin 8 RX (GPIO 9), pin 9 CTS (GPIO 10), pin 10 RTS (GPIO 11), pin 2/4 GND;
- adattatore USB-seriale TTL a 3,3 V con TX e RX incrociati; il VCC dell'adattatore non va collegato;
- il formato (bit, parità, stop) viene dal mode word dell'8251, la velocità da `baud =` in `config.ini` (default 9600); `flusso = 1` attiva CTS/RTS;
- attenzione: il Disk BASIC imposta da solo mode FEh, cioè **8E2**, e `PRINT #0` trasmette così. Con il terminale a 8N1 metà dei caratteri arriva sbagliata. `formato = 8N1` in `config.ini` (v19) fissa il formato e ignora il mode word;
- il core 1 mette i byte in due code da 64 byte (`tx_buf`, `rx_buf`) e il core 0 le travasa nella UART. TxRDY si spegne a coda piena; con RxE spento i byte ricevuti si scartano, come sull'8251;
- programma di prova `firmware/arduino/seriale_test.bas`: manda un saluto, poi fa l'eco fra il terminale e lo schermo. Il disco `DiskBASIC_seriale.sf7` contiene Disk BASIC 1.1p con `SERTEST.BAS` e `DISKXFER.BAS` (dump del disco in esadecimale con `PRINT #0`).

**12/11/2026, primo boot sull'hardware.** Con il firmware v12 l'SC-3000 mostra "IPL is loading : disk BASIC ver 1.1p", poi "SEGA SC-3000 Disk BASIC ver 1.1p … 18669 Bytes free · Ready".

Dopo il primo boot, sull'hardware funzionano anche `SAVE`, `FILES` e la scrittura sulla microSD (firmware v13-v14). Altri problemi risolti:
- Un falso CTRL+FUNC+W attivava la protezione da scrittura ("Hard write protected"). Ora una combinazione deve restare stabile per 60 ms.
- Con FUNC il BASIC inserisce parole chiave (FUNC+R = RESTORE, anche con SHIFT+FUNC), quindi i modificatori sono diventati **CTRL+SHIFT**, configurabili con `tasti =` in `config.ini`.
- Analizzare i tasti subito dopo ogni lettura della tastiera faceva perdere allo Z80 il ciclo successivo (blocco nel menu di GamesCart e combinazioni non riconosciute). Ora il core 1 accoda solo riga, porta e dato (`g_kq`) e l'analisi la fa il core 0. Regola generale: dopo la fine di uno strobe il core 1 non deve fare più di pochi cicli di lavoro.
- Aggiunte le sottocartelle sulla microSD: ".." per salire, CR per entrare. `last.txt` salva i percorsi completi.
- Il reset da tastiera ora azzera la RAM. Con la RAM intatta l'IPL faceva un avvio "a caldo" senza reinizializzare l'8255 e rispondeva "disk not ready".

Problemi trovati e risolti lungo la strada:
- Sul primo SC-3000 lo slot era difettoso (non partiva neanche la cartuccia BASIC originale), e la diagnostica mostrava A0/A1 sempre a 1.
- L'OLED era danneggiato; sostituito.
- Le tabelle costanti erano finite in flash: ora sono forzate in RAM con `SF7K_RAMDATA`.
- L'avvio dei comandi FDC dentro il ciclo di bus richiedeva ~850 ns, al limite, e faceva perdere allo Z80 la lettura successiva. Ora `defer_cmd`: il core 1 mette il controller in FDC_BUSY (MSR = 10h) e il comando lo avvia il core 0 con `fdc_service()`.

Diagnostica nel firmware (Monitor seriale, 115200 baud):
- statistiche del bus ogni 5 s;
- traccia dei cicli e linee d'indirizzo bloccate quando il bus è fermo nello stub;
- schermo dell'SC-3000 ricostruito spiando le scritture al VDP;
- traccia degli accessi E1-EF;
- comandi `s` (schermo), `i` (traccia I/O), `r` (reset).

### Pulsanti: errore del PCB v0.4 e soluzione
La cartuccia entra per 45 mm nel case dell'SC-3000. Fuori restano solo i primi ~59 mm dal bordo superiore, dove ci sono modulo, microSD, OLED e LED. SW1-SW4 (63-79 mm) e in parte J3 finiscono invece dentro. I pulsanti non si montano: lo stesso lavoro lo fanno le combinazioni **CTRL+SHIFT+tasto** sulla tastiera dell'SC-3000 (modulo `sf7k_kbd`):
- R = reset;
- ←/→ = immagine precedente/successiva;
- CR = inserisci;
- W = protezione;
- 1/2 = drive.

L'RP2350 campiona D0-D7 durante le letture dell'8255 interno (A5 = 0, A6 = 1, di solito DCh-DDh) e segue le scritture sulla porta C (riga selezionata, anche con BSR). Non pilota mai il bus in questi cicli. Limite: servono programmi che leggono la tastiera.

**Immagine all'accensione** (modulo `sf7k_boot`). Per il drive 0 si sceglie, in quest'ordine:
1. l'ultima inserita con CTRL+SHIFT+CR (`last.txt` sulla microSD, scritto solo quando si inserisce un disco);
2. `default0` in `config.ini`;
3. il primo disco di sistema con "BASIC" nel nome;
4. il primo disco di sistema, oppure la prima immagine.

Per il drive 1 valgono solo `last.txt` e `default1`.

Se l'ultima immagine non è di sistema, l'IPL si ferma su "set SYSTEM-DISK and hit space key". In quel momento legge la tastiera, quindi si può cambiare disco con CTRL+SHIFT+→ e CR e poi premere spazio (verificato sul banco di prova). Durante il caricamento vero e proprio, invece, l'IPL non legge la tastiera.

Riserva: pulsanti esterni collegati con fili ai fori di SW1-SW4. In una futura revisione del PCB i tasti e J3 vanno sopra la linea dei 45 mm.

**PCB v0.5 (23/11/2026): montato e funzionante** con il firmware v32 (`SF8000_v32_pcb05.uf2`). Montaggio: modulo WeAct su distanziali da 2,5 mm, OLED basso sul PCB, LED in piedi, strip seriale J3 angolata. Guscio stampabile in `SF-8000/shell` (`make_shell.py`, parametrico): forma e misure della SD-1000 (108 × 82 × 21 mm), finestre per OLED, LED, USB-C, microSD e J3, colonnine rinforzate con inserti a caldo M2 e viti M2 × 12 a testa svasata.

## 11bis. Opzioni di `config.ini`
File di testo facoltativo nella cartella principale della microSD, letto all'accensione. Una opzione per riga nella forma `chiave = valore`; gli spazi intorno a `=` non contano, le righe che iniziano con `#` o `;` sono commenti, le opzioni mancanti prendono il valore predefinito. I nomi delle chiavi sono rimasti in italiano per compatibilità con le schede già preparate.

| Chiave | Valori | Predefinito | Effetto |
|---|---|---|---|
| `menu` | `0` / `1` | `1` | `1`: all'accensione il menu a video (con lo splash). `0`: si riparte dall'ultima scelta, cioè la cartuccia della riga `cart=` di `last.txt` oppure l'IPL con i dischi di `last.txt`. |
| `default0` | nome o percorso | – | Immagine del drive 0 quando `last.txt` non ne indica una (o il file non esiste più). Senza, si sceglie da solo il primo disco di sistema della cartella principale. |
| `default1` | nome o percorso | – | Come sopra, per il drive 1 (senza scelta automatica). |
| `baud` | 50…921600 | `9600` | Velocità della seriale 8251 sulla UART (J3). |
| `flusso` | `1` / `0` | `0` | `1` (o `s`): controllo di flusso hardware CTS/RTS. |
| `formato` | es. `8N1`, `8E2`, `7E1` | dal programma | Formato fisso della seriale (bit, parità N/E/O, stop). Senza questa riga vale il mode word scritto dal programma: il Disk BASIC imposta 8E2. |
| `led_motor` | `power` / `sd` / `motor` | `power` | LED MOTOR (D2): `power` acceso finché la cartuccia è alimentata, `sd` acceso durante gli accessi alla microSD (+150 ms), `motor` acceso con il motore del floppy come prima (v33). |
| `tasti` | `ctrl+shift`, `ctrl+func`, `ctrl+graph` | `ctrl+shift` | Modificatori dei tasti rapidi (R, ←/→, CR, W, 1/2, M). Con FUNC il BASIC inserisce parole chiave. |
| `cart_ram` | 1…16 (KB) | automatico | RAM della cartuccia in C000-FFFF, ripetuta (arrotondata a potenza di 2). Senza questa riga: 16 KB lineari per le ROM senza mapper (fino a 48 KB), 2 KB per quelle con il mapper Sega. |
| `cart_ram8000` | `auto` / `0` / `1` | `auto` | RAM di 16 KB in 8000-BFFF: `auto` per le ROM fino a 32 KB (che quindi hanno 32 KB lineari 8000-FFFF, come sulla SD-1000), `0` mai, `1` sempre. |
| `cart_ram32k` | nomi separati da virgola | – | ROM che vogliono 32 KB di RAM continua in 8000-FFFF anche con altre impostazioni (dalla v31 le ROM fino a 32 KB li hanno già). Basta una parte del nome, con o senza estensione, maiuscole e minuscole indifferenti (v32). |
| `oled` | 1…8 | `1` | Solo per display OLED diversi: 1-4 multiplex a 32 righe, 5-8 a 64 righe, con COM pins 02h/12h/22h/32h. |
| `oled_com` | `0x02` `0x12` `0x22` `0x32` | – | COM pins dell'SSD1306 (alternativa a `oled`). |
| `oled_flip` | `1` | – | Ruota lo schermo OLED di 180°. |

Esempio:
```
# SF-8000
menu = 1
default0 = Disk BASIC (Japan) (Rev 1) (SF-7000) (Program).sf
baud = 19200
formato = 8N1
cart_ram32k = Basic Level III B (Japan).sc
```

`last.txt` invece lo scrive la cartuccia: riga 1 e 2 le immagini dei drive 0 e 1 (`-` = vuoto), riga 3 `cart=percorso` se l'ultima scelta è una cartuccia.

## 11ter. Dischi floader (istantanee di cassette)
Molti dischi SF-7000 in circolazione sono fatti con floader (github.com/fabiodl/floader): non contengono file ma un'istantanea di MAME (64 KB di RAM con il BASIC Level 3, VRAM, registri) che il settore "SYS:" ricarica al BOOT. Nella raccolta dell'utente (591 immagini) 441 dischi sono salvati con il BASIC fermo a 6C08h e programma vuoto a 9800h, mentre il listato è scollegato più avanti in RAM: al BOOT compare "Ready" e RUN non fa niente, su un SF-7000 vero come sulla SF-8000.

`firmware/tools/floader_tool.py` (Python 3, senza moduli): ricostruisce la RAM dell'istantanea (verificata con il CRC di INFO.TXT), classifica i dischi e ripara solo il difetto conosciuto ricollegando il programma (`--fix --outdir CARTELLA`, stessa struttura di cartelle; `--all` copia anche gli altri). Con `--extract DiskBASIC.sf -o out.sf7` copia i programmi BASIC come file .BAS su un disco Disk BASIC (si caricano con LOAD "NOME.BAS"): le codifiche dei comandi dei due BASIC sono compatibili.

## 12. Punti aperti
1. Altezza totale nel guscio: modulo su strip femmina ribassate o saldato direttamente.
2. Verso del rilevamento scheda della microSD (DET_A/DET_B): si gestisce in firmware.
3. GPIO 40-44 su D3-D7 (vedi §4): da correggere nella prossima revisione.

**Modo cartuccia (firmware v21-v23, provato sull'hardware: Pachinko, The Castle, BASIC Level II e III, doppio RESET).** I file `.rom`, `.bin`, `.sc`, `.sg` compaiono nelle cartelle insieme ai dischi; CTRL+SHIFT+CR su una ROM la carica nel buffer dei dischi (fino a 256 KB) e riparte da 0000h come una cartuccia normale:
- 0000-BFFF ROM (le ROM piccole ripetute); oltre 48 KB paginazione Sega (FFFD/FFFE/FFFF, primo KB fisso);
- RAM (firmware v23), secondo le note di Charles MacDonald: la RAM interna dell'SC-3000 è sempre disattivata (B3 a +5 V), quindi la fornisce la cartuccia:
  - C000-FFFF: 2 KB ripetuti, come la RAM interna (`cart_ram = 1…16` in `config.ini`);
  - 8000-BFFF: 16 KB per tutte le ROM fino a 32 KB (BASIC Level III A, The Castle, Safari Hunting); `cart_ram8000 = 0/1/auto`;
  - BASIC Level III B: 32 KB continui 8000-FFFF, riconosciuto dal nome del file ("basic" + "III B") o elencato in `cart_ram32k = nome1, nome2`;
- le porte E0-EF non rispondono: la console vede solo la cartuccia;
- **doppio RESET**: il tasto RESET dell'SC-3000 genera un NMI; il firmware lo riconosce dalla sequenza "due scritture e lettura di 0066h". Due pressioni distinte (più di 200 ms, entro 1,2 s) riportano al modo SF-7000 con i dischi di prima; una pressione sola resta la pausa del gioco;
- `last.txt` ha una terza riga `cart=percorso`: all'accensione riparte la cartuccia; uscendo con il doppio RESET la riga sparisce;
- modulo portabile `sf7k_cart` (test `test_cart`; nel banco di prova `-r rom -n secondi`).

**Menu a video (firmware v24-v25; v24 provato sull'hardware).** Dalla v25 testi in inglese, cornice completa (con i caratteri a T e gli angoli in basso), schermata iniziale (bitmap 256×192 generata da `make_splash.py`, con il jingle della SD-1000) solo all'accensione: il firmware mette 1 nel byte 7FE0h della ROM del menu. Una ROM CVBasic incorporata nel firmware (`menu/menu.bas`, derivata dal menu della SD-1000) parte come una cartuccia (RAM 16 KB in C000-FFFF) e mostra la cartella corrente con un'icona per tipo: cartella, dischetto, chip (ROM), SF-7000 (prima voce: torna all'SF-7000 con il disco già nel drive 0), freccia (".."). Comandi: joystick 1 (su/giù, sinistra/destra = pagina, tasto 1 = apri, tasto 2 = su) o tastiera (frecce, CR, HOME/CLR). Scambio in RAM: comando in E000h (1 pagina, 2 apri, 5 su), risposta del firmware con 18 righe già pronte da E100h (modulo `sf7k_menu`). Si apre all'accensione (`menu = 0` in `config.ini` per partire come prima), con il doppio RESET da un gioco, con CTRL+SHIFT+M e con il tasto BOOT. Dal Disk BASIC il doppio RESET non è riconosciuto (servirebbero cicli in più nel percorso di lettura dell'SF-7000).

**Firmware v26-v27.** v26: schermata iniziale con sfondo nero, "SF-8000" giallo in stile inline, testi bianchi e righe bianche/rosse/blu; testi dell'OLED in inglese. v27: nome del prodotto "Ultimate Control Station" (sullo splash e nel README; restano invariati i riferimenti alla "Super Control Station" originale di Sega, per esempio il nome del file dell'IPL); commenti del codice, messaggi del Monitor seriale e README in inglese, per la pubblicazione. Il codice è identico alla v26.

**Firmware v28.** Finestra del doppio RESET allargata a 2,5 s (con Guzzler la seconda pressione non veniva riconosciuta e il gioco restava in pausa). Ogni NMI visto in modo cartuccia viene scritto sul Monitor seriale ("NMI n at t ms"), per capire gioco per gioco se il tasto RESET arriva. Nuova combinazione del joystick 1 per tornare al menu: giù + entrambi i pulsanti tenuti per 3 s (il joystick è la riga 7 dell'8255 della tastiera, quindi la cartuccia lo vede sul bus come i tasti); nel menu è ignorata. Funziona se il gioco legge il joystick in quel momento. v29: corretto un errore della v28 per cui la combinazione scattava subito invece che dopo 3 s (due controlli nello stesso millisecondo davano un tempo trascorso enorme).

**Firmware v30.** Se l'ultima scelta è stata una cartuccia (riga `cart=` di `last.txt`, oppure ROM avviata dal menu), il menu ha come prima voce "Last: nome" con l'icona del chip, che la riavvia con un solo tasto, e all'accensione si apre nella cartella di quella ROM. Scegliendo un disco (o "SF-7000: disco") la voce sparisce. Con `menu = 0` all'accensione riparte direttamente la cartuccia, come prima.

**Firmware v31.** RAM delle cartucce come sulla SD-1000: tutto lo spazio sopra la ROM è RAM lineare, senza ripetizioni. ROM fino a 32 KB: 32 KB in 8000-FFFF (BASIC Level III B ora dà 26620 byte liberi invece di 12284, anche se il nome del file non è riconosciuto); ROM fino a 48 KB: 16 KB in C000-FFFF; ROM con il mapper Sega: 2 KB ripetuti in C000-FFFF come prima. `cart_ram` in `config.ini` forza ancora la dimensione in C000-FFFF.

**Firmware v33.** Il LED MOTOR (D2) di default fa da spia di accensione; con `led_motor = sd` in `config.ini` segnala gli accessi alla microSD, con `led_motor = motor` torna al motore del floppy.

**Firmware v20** (`firmware/arduino/SF8000`): la mappa dei pin è in `board.h`, `SF8000_PCB` 4 o 5 (`SF8000_v20_pcb04.uf2`, `SF8000_v20_pcb05.uf2`). Corretto il LED DISK: resta acceso 150 ms dopo ogni comando del floppy (prima si accendeva per pochi microsecondi). I pin dei LED hanno corrente 12 mA.

### Da fare nella prossima revisione del PCB (v0.5) – fatto nella cartella v0.5
- **D3-D7 su GPIO solo digitali** (0-39), vedi §4.
- **Pulsanti SW1-SW4 e J3 sopra la linea dei 45 mm** dal bordo del pettine: la cartuccia entra per 45 mm nel case.
- **Serigrafia dei segnali di J3** (2×6) accanto a ogni pin: 1 5V, 2 GND, 3 3V3, 4 GND, 5 GP5, 6 GP45, 7 TX, 8 RX, 9 CTS, 10 RTS, 11 SDA, 12 SCL, più il segno del pin 1.
- **Larghezza come la SD-1000 (72,0 mm)**. Il PCB v0.4 (contorno della SF-7326) è largo 73,0 mm nella zona del pettine e 73,31 mm in alto; per entrare nello slot va carteggiato di circa 0,2 mm per lato. La SD-1000 (github.com/aotta/SD-1000), usata da molti senza problemi, ha queste misure:
  - larghezza 72,0 mm (x 72,0-144,0);
  - centro delle dita a 0,11 mm a sinistra del centro della scheda;
  - stesse 22 dita con passo 3,18.

  Nella v0.5: contorno largo 72,0 mm su tutta l'altezza, con le dita in posizione invariata rispetto ai bordi della SD-1000. Il bordo sinistro sta a 35,89 mm dal centro delle dita e il destro a 36,11 mm. Da ricontrollare la microSD (J4), che si inserisce dal bordo sinistro: va riallineata al nuovo bordo.

**Firmware v41 (24/12/2026), pubblicazione.** Per pubblicare la repo senza software Sega l'IPL non è più incorporato (`ipl_builtin.h` eliminato, anche dalla storia di git, insieme agli UF2 vecchi, a `SF8000_test/images.h` e a `test/dump.txt`): si legge solo da `ipl.rom` (8192 byte) nella radice della microSD. Senza `ipl.rom` il menu mostra "No ipl.rom: cartridges only", la voce "SF-7000" sparisce e scegliere un disco lascia nel menu; le cartucce funzionano. All'accensione, senza IPL, si apre sempre il menu anche con `menu = 0`. README in inglese, licenza MIT.
