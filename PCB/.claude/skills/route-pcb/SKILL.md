---
name: route-pcb
description: Sbroglia il PCB WaterDispenser con Freerouting 2.6.0 (C:\tools\freerouting-2.6.0.jar) - export DSN da KiCad 10, autorouting headless, import della .ses, riempimento zone GND e DRC. Usare quando serve sbrogliare o risbrogliare la scheda.
---

# Sbroglio con Freerouting

Strumenti: KiCad 10 in `C:/Program Files/KiCad/10.0/bin/` (`kicad-cli.exe`, `python.exe` con `pcbnew`), Freerouting in `C:\tools\freerouting-2.6.0.jar`, Java 21+ nel PATH. Comandi da `PCB/`.

1. **Controlli prima**: le net di potenza nuove sono nei pattern della classe Power del `.kicad_pro`; DRC senza errori di parità o courtyard (le `unconnected_items` sono attese).
2. **Esporta il DSN** (le classi Default/Power finiscono nel DSN):
   ```bash
   "C:/Program Files/KiCad/10.0/bin/python.exe" -c "import pcbnew; b=pcbnew.LoadBoard('WaterDispenser.kicad_pcb'); print(pcbnew.ExportSpecctraDSN(b,'WaterDispenser.dsn'))"
   ```
3. **Autorouting headless** (in background: può durare minuti):
   ```bash
   java -jar C:/tools/freerouting-2.6.0.jar -de WaterDispenser.dsn -do WaterDispenser.ses -mp 30 --gui.enabled=false
   ```
   Il log riporta le connessioni non sbrogliate: devono essere 0.
4. **Importa la `.ses`, riempi le zone e salva**:
   ```bash
   "C:/Program Files/KiCad/10.0/bin/python.exe" -c "import pcbnew; b=pcbnew.LoadBoard('WaterDispenser.kicad_pcb'); assert pcbnew.ImportSpecctraSES(b,'WaterDispenser.ses'); pcbnew.ZONE_FILLER(b).Fill(b.Zones()); b.Save('WaterDispenser.kicad_pcb')"
   ```
5. **DRC**:
   ```bash
   "C:/Program Files/KiCad/10.0/bin/kicad-cli.exe" pcb drc --schematic-parity -o drc.rpt WaterDispenser.kicad_pcb
   ```
   Obiettivo: 0 `unconnected_items`, 0 clearance/short, 0 parità. Controllare che il piano GND non sia spezzato sotto i DRV8833 e il boost, e che non ci siano isole di rame isolate significative.
6. **Render** in `docs/3d/` (esclusa dal repo):
   ```bash
   "C:/Program Files/KiCad/10.0/bin/kicad-cli.exe" pcb render --side top --quality high -w 1600 -h 1200 -o docs/3d/WaterDispenser_top.png WaterDispenser.kicad_pcb
   ```
7. Commit locale di `.kicad_pcb` e `.dsn`; push solo su conferma dell'utente.
