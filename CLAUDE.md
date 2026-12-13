# CLAUDE.md

Istruzioni per Claude Code su questo repository. Rispondere in **italiano**; i commenti nel codice vanno scritti in **inglese**, chiari e precisi.

## Progetto

**WaterDispenser**: distributore d'acqua controllato via Zigbee. Una scheda **ESP32-C6** (Zigbee End Device) comanda 5 elettrovalvole bistabili tramite 3 driver DRV8833 e invia al coordinatore pressione, portata e livello batteria.

## Struttura

```
WaterDispenser/
├── CLAUDE.md          # questo file: regole comuni
├── .claude/agents/    # agenti comuni a firmware e PCB (hardware-consistency-checker)
├── Firmware/          # progetto ESP-IDF
│   ├── CLAUDE.md      # regole firmware (build, convenzioni, RAII, strumenti)
│   └── .claude/       # agents, rules, skills del firmware
├── PCB/               # progetto KiCad 10
│   ├── CLAUDE.md      # regole PCB (hardware, sbroglio con Freerouting, verifiche)
│   └── .claude/       # agents, rules, skills del PCB
├── Case/              # case stagno stampabile 3D (FreeCAD, parametrico)
│   └── CLAUDE.md      # regole del case
└── scripts/           # script copiati da un altro progetto, non ancora adattati
```

Ogni sottocartella ha il proprio `CLAUDE.md` e la propria `.claude/`. Avviando Claude Code dalla root, `Firmware/CLAUDE.md`, `PCB/CLAUDE.md`, le loro regole e le loro skill si caricano la prima volta che si lavora su un file di quella cartella. Gli **agenti** di `Firmware/.claude/agents` e `PCB/.claude/agents` invece si vedono solo avviando Claude Code dentro quella cartella (oppure con `claude --add-dir Firmware` / `--add-dir PCB`). Avviando dentro una sottocartella, questo `CLAUDE.md` e gli agenti della root vengono caricati comunque.

## Regole comuni

- Pin GPIO, endpoint e canale Zigbee si definiscono solo in `Firmware/main/include/config.h`; lo schema in `PCB/` deve restare allineato. Ogni modifica a pin o net va fatta in entrambi e poi verificata con l'agente `hardware-consistency-checker` (in `.claude/agents/`).
- Hardware di riferimento: PCB rev 0.2 (dettagli in `PCB/CLAUDE.md` e `PCB/README.md`). Valvole S211 bistabili, 4.5 V, bobina 9 Ω, impulso nominale 30 ms (firmware 50 ms), impulso positivo = apre.
- Git: commit con l'email no-reply già configurata; `PCB/docs/` resta fuori dal repo; push solo su conferma dell'utente. Non committare `build/`, `managed_components/`, `.cache/`, `sdkconfig.old`.

## Problemi noti

Elenco aggiornato nella sezione "Known issues" di [`Firmware/README.md`](Firmware/README.md) (ADC condiviso, avvio BDB, lock Zigbee, retry dello steering, Build ID, scale ZCL, strapping pin).
