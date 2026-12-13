---
name: build-flash
description: Compila, flasha e monitora il firmware WaterDispenser su ESP32-C6 con idf.py. Usare quando serve buildare, flashare, cancellare la NVRAM Zigbee o leggere i log seriali.
---

# Build e flash WaterDispenser

Prerequisiti: ambiente ESP-IDF >= 5.4.1 attivo (`export.ps1` / `export.sh`), scheda ESP32-C6 collegata (di default `COM6`, vedi `Firmware/.vscode/settings.json`).

0. Entrare nella cartella del firmware (tutti i comandi seguenti partono da qui):
   `cd Firmware`
1. Target (solo la prima volta o dopo un `fullclean`):
   `idf.py set-target esp32c6`
2. Build:
   `idf.py build`
3. Flash e monitor:
   `idf.py -p COM6 flash monitor` (uscita dal monitor: `Ctrl-]`)
4. Reset completo della rete Zigbee (cancella anche le partizioni `zb_storage`/`zb_fct`):
   `idf.py -p COM6 erase-flash` e poi di nuovo il passo 3.
   In alternativa: tenere premuto il pulsante su GPIO14 durante l'accensione (factory reset software).

Dopo la build controllare che non ci siano warning nuovi e, nei log, le righe `Network steering successful!` e `Sensor Report - Pressure ... Flow ...`.
