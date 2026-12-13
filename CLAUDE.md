# CLAUDE.md

Istruzioni per Claude Code su questo repository. Rispondere in **italiano**; i commenti nel codice vanno scritti in **inglese**, chiari e precisi.

## Progetto

**WaterDispenser**: distributore d'acqua controllato via Zigbee. Una scheda **ESP32-C6** (Zigbee End Device) comanda 5 elettrovalvole bistabili tramite 3 driver DRV8833 e invia al coordinatore pressione, portata e livello batteria.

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
