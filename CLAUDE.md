# CLAUDE.md

Istruzioni per Claude Code su questo repository. Rispondere in **italiano**; i commenti nel codice vanno scritti in **inglese**, chiari e precisi.

## Progetto

**WaterDispenser**: distributore d'acqua controllato via Zigbee. Una scheda **ESP32-C6** (Zigbee End Device) comanda 5 elettrovalvole bistabili tramite 3 driver DRV8833 e invia al coordinatore pressione, portata e livello batteria.

### Hardware (PCB rev 0.2, dettagli in `PCB/README.md`)

- Scheda 60 x 42 mm, **2 strati**, angoli arrotondati R 3 mm, componenti solo sul top; antenna del modulo sporgente dal bordo superiore.
- Connettori JST XH (valvole J4–J8 sul bordo inferiore, sensori J9/J10, VM_EXT J3), batteria JST-PH (J2), USB-C (J1); UART solo su piazzole di test (J11: 3V3/TX/RX/GND).
- Protezioni: USBLC6-2SC6 su USB, P-MOS contro l'inversione della batteria, PTC su VM_EXT.
- Valvole S211 bistabili: 4.5 V, bobina 9 Ω (circa 0.5 A), impulso nominale 30 ms (firmware 50 ms), positivo = apre.
- Alimentazione valvole: boost **MT3608** a circa 4.7 V (VM_BOOST, default di JP1), abilitato da DRV_NSLEEP: acceso solo durante l'impulso. nSLEEP ha pull-down R17 100k (driver e boost spenti durante reset/boot). 10 µF in più vicino a ogni DRV8833.
- Valvola 2 IN2 su **GPIO0** (non più GPIO9, strapping/BOOT). Liberi solo i canali BIN1/BIN2 di U6 (eventuale sesta valvola).
- Firmware: un comando di APERTURA viene rifiutato se la batteria è sotto `VALVE_OPEN_MIN_BATTERY_V` (3.4 V, `config.h`); la CHIUSURA viene sempre eseguita.
- Ogni modifica a pin/net va fatta sia in `config.h` sia nello schema, poi ricontrollata con l'agente `hardware-consistency-checker`.

## Struttura

```
WaterDispenser/
├── Firmware/   # progetto ESP-IDF (vedi Firmware/README.md)
│   ├── main/            # sorgenti .c
│   ├── main/include/    # header; config.h = pin, endpoint, canale Zigbee
│   ├── partitions.csv
│   └── sdkconfig.defaults
├── PCB/        # progetto KiCad WaterDispenser.kicad_pro/.kicad_sch/.kicad_pcb (vedi PCB/README.md)
├── scripts/    # script copiati da un altro progetto, non ancora adattati
└── .claude/    # agents, skills, rules
```

Moduli firmware principali: `main.c` (Zigbee, endpoint, comandi On/Off, task di report), `bistable_valve_handler.c`, `flow_sensor.c`, `adc_reader.c`, `pressure_sensor.c`, `battery_sensor.c`, `gpio_button_handler.c`.

## Comandi

Tutti i comandi `idf.py` vanno lanciati **dentro `Firmware/`** (ESP-IDF >= 5.4.1, librerie Zigbee 1.6.4 dal Component Manager):

```bash
cd Firmware
idf.py set-target esp32c6
idf.py build
idf.py -p COM6 flash monitor     # Ctrl-] per uscire
idf.py -p COM6 erase-flash       # reset completo della rete Zigbee
```

PCB: aprire `PCB/WaterDispenser.kicad_pro` con KiCad 10. I pin dello schema devono restare allineati a `config.h`.

## Convenzioni

Le regole complete sono in [`.claude/rules/esp-idf-firmware.md`](.claude/rules/esp-idf-firmware.md). In sintesi:
- pin GPIO, endpoint e canale solo in `Firmware/main/include/config.h`;
- ogni nuovo `.c` va aggiunto a `SRCS` in `Firmware/main/CMakeLists.txt`;
- moduli sensore con `xxx_init_and_start()`, getter protetti da mutex, `xxx_deinit()` e flag `simulate_data`;
- letture analogiche sempre tramite `adc_reader`;
- chiamate allo stack Zigbee da task esterni tra `esp_zb_lock_acquire()` / `esp_zb_lock_release()`;
- al boot tutte le valvole vanno chiuse; non ridurre `VALVE_PULSE_DURATION_MS` sotto 30 ms;
- non modificare `sdkconfig` a mano; non committare `build/`, `managed_components/`, `.cache/`, `sdkconfig.old`.

### Gestione risorse (RAII in C)

Regole in [`.claude/rules/raii-risorse.md`](.claude/rules/raii-risorse.md). In sintesi: un solo proprietario per risorsa; init con un unico cleanup (`ESP_GOTO_ON_ERROR` + `err:`) e rilascio in ordine inverso; `deinit` idempotenti; mutex e lock Zigbee con ambito (`SCOPED_MUTEX`, `SCOPED_ZB_LOCK` da `raii.h`); niente `vTaskDelete` esterno su task che possono tenere un mutex; DRV8833 sempre riportati in sleep su ogni percorso. Il firmware resta in C: una migrazione a C++ va approvata esplicitamente.

## Strumenti Claude

- Skill [`build-flash`](.claude/skills/build-flash/SKILL.md): build, flash, monitor ed erase della scheda.
- Skill [`raii-refactor`](.claude/skills/raii-refactor/SKILL.md): conversione di un modulo ai pattern RAII in C (template `raii.h` incluso).
- Agente [`firmware-reviewer`](.claude/agents/firmware-reviewer.md): revisione in sola lettura delle modifiche a `Firmware/main/` (concorrenza, Zigbee, scale ZCL, pin).
- Agente [`resource-auditor`](.claude/agents/resource-auditor.md): audit in sola lettura di leak, rollback, lock e ciclo di vita dei task.
- Agente [`zigbee-expert`](.claude/agents/zigbee-expert.md): commissioning BDB, segnali, cluster e scale ZCL, reporting, thread safety dello stack.
- Agente [`low-power-expert`](.claude/agents/low-power-expert.md): consumi, power management, Sleepy End Device, autonomia della batteria.
- Agente [`hardware-consistency-checker`](.claude/agents/hardware-consistency-checker.md): coerenza pin firmware/PCB, strapping pin, DRV8833 durante reset, range ADC.

## Problemi noti

Elenco aggiornato nella sezione "Known issues" di [`Firmware/README.md`](Firmware/README.md) (ADC condiviso, avvio BDB, lock Zigbee, retry dello steering, Build ID, scale ZCL, strapping pin).
