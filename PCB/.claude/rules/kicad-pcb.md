# Regole PCB WaterDispenser (KiCad 10)

Percorsi relativi a `PCB/`.

- **KiCad 10** (`C:/Program Files/KiCad/10.0/bin/`): `kicad-cli` per DRC/ERC/render/export, il `python.exe` della stessa cartella per gli script `pcbnew`. Il PCB è salvato in formato KiCad 10.
- **2 strati**, componenti solo sul top, piani GND su F.Cu e B.Cu. Non proporre 4 strati: è una decisione già presa.
- **Sbroglio solo con Freerouting** (`C:\tools\freerouting-2.6.0.jar`), seguendo la skill `route-pcb`. Non sbrogliare a mano tracce che Freerouting può fare, salvo ritocchi dopo il DRC.
- **Classi di net** nel `.kicad_pro`: Default (0.2 mm, clearance 0.15 mm, via 0.6/0.3) e Power (0.4 mm, via 0.6/0.3). Ogni nuova net di alimentazione, GND o uscita valvola va aggiunta ai pattern di Power (i nomi hanno il prefisso `/`, es. `/VM_BOOST`) prima di esportare il DSN.
- **Bordo**: rame ad almeno 0.5 mm dal bordo (min_copper_edge_clearance); contorno con angoli arrotondati R 3 mm; fori M3 H1–H4 agli angoli. L'antenna dell'ESP32 sporge dal bordo superiore e la sua keep-out area resta fuori dalla scheda: niente rame, tracce o componenti sotto l'antenna.
- **Schema e PCB allineati**: dopo una modifica allo schema rigenerare la netlist e verificare con `kicad-cli pcb drc --schematic-parity` (0 errori di parità). I pin devono restare allineati a `../Firmware/main/include/config.h`.
- **Disaccoppiamento**: condensatori di VM, VCP, VINT dei DRV8833 e del modulo ESP32 vicini ai pin; il boost MT3608 (U8, L1, D3, C24, C25) con loop di commutazione corto.
- **Serigrafia**: riferimenti dei passivi su F.Fab, niente serigrafia sopra le piazzole.
- **Modelli 3D**: quelli assenti nella libreria KiCad vanno in `3dmodels/` (`${KIPRJMOD}/3dmodels/...`).
- **File generati**: render e STEP in `docs/3d/`, esclusa dal repo; il `.dsn` e la `.ses` si rigenerano a ogni sbroglio.
