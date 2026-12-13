# Regole firmware WaterDispenser (ESP-IDF)

Struttura del repository: `Firmware/` (progetto ESP-IDF), `PCB/` (KiCad), `scripts/` (utility). Tutti i percorsi sotto sono relativi a `Firmware/`; build e `idf.py` si lanciano da dentro `Firmware/`.

- Target: **ESP32-C6**, ESP-IDF >= 5.4.1, esp-zigbee-lib / esp-zboss-lib 1.6.4, ruolo Zigbee End Device (ZED).
- Tutti i pin GPIO, gli endpoint Zigbee e il canale vanno definiti **solo** in `main/include/config.h`. Non duplicarli in altri header.
- Ogni nuovo modulo `.c` va aggiunto a `SRCS` in `main/CMakeLists.txt`, con header in `main/include/`.
- I moduli sensore seguono lo schema esistente: `xxx_init_and_start(...)`, getter thread-safe protetti da mutex, `xxx_deinit()`, flag `simulate_data` per test senza hardware.
- Le letture analogiche passano sempre da `adc_reader` (un'istanza per sensore), mai da chiamate ADC dirette.
- Le chiamate allo stack Zigbee (`esp_zb_zcl_set_attribute_val`, reporting, ecc.) fatte da task diversi da `esp_zb_task` vanno racchiuse tra `esp_zb_lock_acquire(portMAX_DELAY)` / `esp_zb_lock_release()`.
- Sicurezza valvole: al boot tutte le valvole bistabili devono ricevere l'impulso di CHIUSURA; l'impulso dura `VALVE_PULSE_DURATION_MS` (>= 30 ms) e i DRV8833 tornano in sleep subito dopo.
- Commenti nel codice in **inglese**, chiari e precisi (spiegano il perché, i vincoli hardware/Zigbee e le unità di misura). I messaggi di log restano coerenti con quelli del modulo. Usare `ESP_LOGx` con un `TAG` per modulo.
- Non modificare `sdkconfig` a mano: usare `idf.py menuconfig` o `sdkconfig.defaults`.
- Non committare `build/`, `managed_components/`, `.cache/`, `sdkconfig.old`.
- Gestione risorse (init/deinit, mutex, task, handle, lock Zigbee): seguire `Firmware/.claude/rules/raii-risorse.md`.
