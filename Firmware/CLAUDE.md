# CLAUDE.md — Firmware

Regole per il firmware ESP-IDF del WaterDispenser. Valgono insieme al `CLAUDE.md` della root (lingua, regole comuni, git). Percorsi relativi a `Firmware/`.

## Panoramica

ESP32-C6 Zigbee End Device. Moduli principali: `main.c` (Zigbee, endpoint, comandi On/Off, task di report), `bistable_valve_handler.c`, `flow_sensor.c`, `adc_reader.c`, `pressure_sensor.c`, `battery_sensor.c`, `gpio_button_handler.c`. Pin, endpoint e canale in `main/include/config.h`.

Comportamento legato all'hardware rev 0.2:
- valvola 2 IN2 su **GPIO0** (non più GPIO9, strapping/BOOT); nSLEEP dei DRV8833 ha il pull-down R17 e abilita anche il boost MT3608 delle valvole;
- un comando di APERTURA viene rifiutato se la batteria è sotto `VALVE_OPEN_MIN_BATTERY_V` (3.4 V, `config.h`); la CHIUSURA viene sempre eseguita.

## Comandi

Da lanciare dentro `Firmware/` (ESP-IDF >= 5.4.1, librerie Zigbee 1.6.4 dal Component Manager):

```bash
idf.py set-target esp32c6
idf.py build
idf.py -p COM6 flash monitor     # Ctrl-] per uscire
idf.py -p COM6 erase-flash       # reset completo della rete Zigbee
```

## Convenzioni

Regole complete in [`.claude/rules/esp-idf-firmware.md`](.claude/rules/esp-idf-firmware.md). In sintesi:
- pin GPIO, endpoint e canale solo in `main/include/config.h`;
- ogni nuovo `.c` va aggiunto a `SRCS` in `main/CMakeLists.txt`;
- moduli sensore con `xxx_init_and_start()`, getter protetti da mutex, `xxx_deinit()` e flag `simulate_data`;
- letture analogiche sempre tramite `adc_reader`;
- chiamate allo stack Zigbee da task esterni tra `esp_zb_lock_acquire()` / `esp_zb_lock_release()`;
- al boot tutte le valvole vanno chiuse; non ridurre `VALVE_PULSE_DURATION_MS` sotto 30 ms;
- non modificare `sdkconfig` a mano (usare `menuconfig` o `sdkconfig.defaults`).

### Gestione risorse (RAII in C)

Regole in [`.claude/rules/raii-risorse.md`](.claude/rules/raii-risorse.md). In sintesi: un solo proprietario per risorsa; init con un unico cleanup (`ESP_GOTO_ON_ERROR` + `err:`) e rilascio in ordine inverso; `deinit` idempotenti; mutex e lock Zigbee con ambito (`SCOPED_MUTEX`, `SCOPED_ZB_LOCK` da `raii.h`); niente `vTaskDelete` esterno su task che possono tenere un mutex; DRV8833 sempre riportati in sleep su ogni percorso. Il firmware resta in C: una migrazione a C++ va approvata esplicitamente.

## Strumenti Claude

- Skill [`build-flash`](.claude/skills/build-flash/SKILL.md): build, flash, monitor ed erase della scheda.
- Skill [`raii-refactor`](.claude/skills/raii-refactor/SKILL.md): conversione di un modulo ai pattern RAII in C (template `raii.h` incluso).
- Agente [`firmware-reviewer`](.claude/agents/firmware-reviewer.md): revisione in sola lettura delle modifiche a `main/` (concorrenza, Zigbee, scale ZCL, pin).
- Agente [`resource-auditor`](.claude/agents/resource-auditor.md): audit in sola lettura di leak, rollback, lock e ciclo di vita dei task.
- Agente [`zigbee-expert`](.claude/agents/zigbee-expert.md): commissioning BDB, segnali, cluster e scale ZCL, reporting, thread safety dello stack.
- Agente [`low-power-expert`](.claude/agents/low-power-expert.md): consumi, power management, Sleepy End Device, autonomia della batteria.
- Agente comune [`hardware-consistency-checker`](../.claude/agents/hardware-consistency-checker.md) (root): coerenza pin firmware/PCB.

Gli agenti di questa cartella sono disponibili avviando Claude Code dentro `Firmware/` (o con `claude --add-dir Firmware`).
