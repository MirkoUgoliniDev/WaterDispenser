# CLAUDE.md — PCB

Regole per il progetto KiCad del WaterDispenser. Valgono insieme al `CLAUDE.md` della root (lingua, regole comuni, git). Percorsi relativi a `PCB/`. Dettagli dei blocchi in [`README.md`](README.md).

## Hardware (rev 0.2)

- Scheda 60 x 42 mm, **2 strati** (non passare a 4 strati), angoli arrotondati R 3 mm, componenti solo sul top, piani GND su entrambi i lati. Antenna dell'ESP32-C6-MINI-1 sporgente dal bordo superiore (layout Espressif "antenna fuori dalla scheda").
- Connettori JST XH (valvole J4–J8 sul bordo inferiore, sensori J9/J10, VM_EXT J3), batteria JST-PH (J2), USB-C (J1); UART solo su piazzole di test (J11: 3V3/TX/RX/GND, footprint locale in `WaterDispenser.pretty`).
- Protezioni: USBLC6-2SC6 (U7) su USB, P-MOS Q2 contro l'inversione della batteria, PTC F1 su VM_EXT.
- Valvole: boost **MT3608** (U8) a circa 4.7 V su VM_BOOST, default di JP1, abilitato da DRV_NSLEEP (pull-down R17 100k: driver e boost spenti durante reset/boot). 10 µF di bulk (C26–C28) vicino a ogni DRV8833.
- Valvola 2 IN2 su GPIO0; liberi solo BIN1/BIN2 di U6 (eventuale sesta valvola).

## Strumenti

- KiCad 10: `C:/Program Files/KiCad/10.0/bin/kicad-cli.exe` e il suo Python (`python.exe` nella stessa cartella, modulo `pcbnew`).
- Sbroglio: usare **sempre Freerouting** in `C:\tools\freerouting-2.6.0.jar` (Java 21+). Procedura nella skill [`route-pcb`](.claude/skills/route-pcb/SKILL.md).

## Produzione (JLCPCB)

- File generati da `tools/jlcpcb_export.py` (Python di KiCad, da `PCB/`) in `production/`: Gerber + drill zippati, BOM e CPL nel formato JLCPCB.
- I codici LCSC stanno nella tabella `LCSC` dello script, per valore e footprint: un nuovo componente va aggiunto lì, verificando il codice sul catalogo.
- I connettori (J*) li salda l'utente, tranne l'USB-C J1 che monta JLCPCB: restano fuori da BOM e CPL, insieme a test pad, fori, JP1 e componenti DNP.
- Le rotazioni del CPL vanno controllate nell'anteprima di JLCPCB prima dell'ordine.
- Regole della scheda entro le capacità standard JLCPCB a 2 strati: tracce >= 0.2 mm, clearance 0.15 mm, via 0.6/0.3 mm, rame a 0.5 mm dal bordo.

## Regole

Regole complete in [`.claude/rules/kicad-pcb.md`](.claude/rules/kicad-pcb.md). In sintesi:
- classi di net nel `.kicad_pro`: Default 0.2 mm, **Power** 0.4 mm (alimentazioni, GND, uscite valvole); ogni nuova net di potenza va aggiunta ai pattern di Power;
- rame ad almeno 0.5 mm dal bordo; serigrafia dei passivi su F.Fab;
- dopo ogni modifica: DRC con `--schematic-parity`, render 3D e controllo che non ci siano errori di parità o courtyard;
- i modelli 3D non presenti nella libreria KiCad vanno in `3dmodels/` con percorso `${KIPRJMOD}/3dmodels/...`;
- render e STEP in `docs/` (esclusa dal repo).

## Strumenti Claude

- Skill [`route-pcb`](.claude/skills/route-pcb/SKILL.md): esportazione DSN, autorouting con Freerouting, import della `.ses`, riempimento zone e DRC.
- Agente [`pcb-reviewer`](.claude/agents/pcb-reviewer.md): revisione in sola lettura di schema e layout (DRC, piano di massa, larghezze, disaccoppiamento, antenna).
- Agente comune [`hardware-consistency-checker`](../.claude/agents/hardware-consistency-checker.md) (root): coerenza pin firmware/PCB.

Gli agenti di questa cartella sono disponibili avviando Claude Code dentro `PCB/` (o con `claude --add-dir PCB`).
