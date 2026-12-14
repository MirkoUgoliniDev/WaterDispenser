# WaterDispenser PCB (rev 0.2 – draft)

KiCad project of the controller board. It was generated from `Firmware/main/include/config.h` and must be **reviewed in KiCad before any order**.

| File | Content |
| ---- | ------- |
| `WaterDispenser.kicad_pro` | KiCad project, with the Default (0.2 mm) and Power (0.5 mm: supplies, GND and valve outputs) net classes |
| `WaterDispenser.kicad_sch` | Schematic (one A2 sheet) |
| `WaterDispenser.kicad_pcb` | 60 x 42 mm, 2-layer board with 3 mm rounded corners, all components on the top side, GND planes on both sides, fully routed with Freerouting 2.6.0 and stitched with GND vias |
| `WaterDispenser.kicad_sym` + `sym-lib-table` | Local ESP32-C6-MINI-1 symbol |
| `WaterDispenser.dsn` | Specctra export, for autorouting with Freerouting |
| `3dmodels/` | Local 3D models not shipped with the KiCad 10 library, referenced as `${KIPRJMOD}/3dmodels/...` |
| `WaterDispenser.pretty` + `fp-lib-table` | Local footprints (UART test pads) |

The board file is saved in KiCad 10 format; the schematic is still in KiCad 7 format and is converted on the first save.

## Blocks

- **MCU**: ESP32-C6-MINI-1 (U1). The antenna part of the module overhangs the top edge (Espressif "antenna outside the board" layout), so its keep-out area is off the board. EN (SW1) and BOOT (SW2) buttons (CK KMR2), pull-ups on EN, IO8 and IO9.
- **USB-C** (J1): power and programming through the native USB (IO12/IO13), CC with 5.1k; USBLC6-2SC6 (U7) protects D+, D- and VBUS against ESD.
- **Li-ion 1S battery** (J2, JST-PH, reverse-polarity protection with P-MOS Q2: drain to the connector, gate to GND, so it also lets the charger current through): MCP73831 charger at 500 mA (U2) with charge LED. Load sharing with D1 + Q1 (P-MOS): with USB connected the board runs from VBUS, otherwise from the battery (**VSYS** rail).
- **3.3 V**: AP2112K-3.3 LDO (U3) supplied by VSYS.
- **Battery measurement**: 100k/100k divider on IO2 (factor 2, as in the firmware).
- **Valves**: 3 DRV8833 (U4–U6) with shared nSLEEP on IO4 and a 100k pull-down (R17), so the drivers stay asleep during reset and boot; next to each driver: 100 nF on VM, 10 uF bulk (C26–C28) and the VCP/VINT caps; shared nFAULT with pull-up on IO23. The 5 valves connect to JST XH connectors J4–J8 on the bottom edge.
- **Valve boost**: MT3608 (U8, SOT-23-6) with L1 4.7 uH / 2 A, Schottky D3 (SS14), divider R18 68k / R19 10k (Vout = 0.6 V x (1 + 68k/10k) = about 4.7 V), C24 10 uF in, C25 22 uF out. EN is tied to DRV_NSLEEP, so the boost runs only during a valve pulse and is off (R17 pull-down) the rest of the time. The S211 valves are rated 4.5 V / 9 ohm (about 0.5 A, 30 ms pulse), so the coil voltage no longer depends on the battery charge.
- **Valve supply (VM)**: through solder jumper JP1. By default (1-2) VM = VM_BOOST (output of the boost); cutting 1-2 and closing 2-3 uses connector **J3 VM_EXT** (JST XH) through the resettable fuse F1 (PTC, 1 A hold), at most 10.8 V (DRV8833 limit).
- **Flow meter** (J9, JST XH 3 pins: VSYS, SIG, GND): 10k pull-up to 3.3 V, 1k series and 1 nF to IO3.
- **Pressure sensor** (J10, JST XH 3 pins: VSYS, SIG, GND): to IO1 with R14 = 0R and R15 not fitted. For a 0.5–4.5 V sensor fit a divider on R14/R15.
- **Factory reset button** (SW3, CK KMR2) on IO14, 4 M3 holes.
- **UART** (J11): four 1.5 mm test pads at 2.54 mm pitch (3V3, TX, RX, GND), no component to fit. Flashing and logs normally go through the native USB; the pads are an emergency access with probes or a pogo-pin jig. Footprint in the local library `WaterDispenser.pretty`.

## Connectors

All external connections use **JST XH, 2.5 mm pitch, vertical** (B2B-XH-A / B3B-XH-A, 3 A per contact): crimped cables, keyed housings, and a different family from the JST PH of the battery, so the plugs cannot be swapped. Rev 0.1 used 5.08 mm screw terminals, which took more than a third of the 100 x 75 mm board.

## Differences from the original firmware

- **Valve 3**: the ESP32-C6-MINI-1 has no GPIO10 and GPIO11, so it was moved to **GPIO21/GPIO22**. `config.h` was updated accordingly.
- **DRV8833 nFAULT** now goes to GPIO23. The firmware does not read it yet.
- **Valve 2 IN2** (rev 0.2): moved from GPIO9 (BOOT strapping pin, with pull-up and BOOT button) to **GPIO0**. `config.h` was updated accordingly.

## To do before manufacturing

1. **Routing**: done with Freerouting 2.6.0 (DRC: no electrical errors, silkscreen warnings only). To re-route, export `WaterDispenser.dsn`, run Freerouting, import the `.ses` back (File → Import → Specctra Session), refill the zones (B key) and run DRC. Production files for JLCPCB are generated in `production/` by `tools/jlcpcb_export.py`.
2. **ESP32 footprint**: after opening in KiCad 10, run "Update footprint from library" on U1 (RF_Module:ESP32-C6-MINI-1).
3. **Valve voltage**: check the voltage of your latching valves. Above 4.2 V use VM_EXT; above 10.8 V the DRV8833 is not enough.
4. **Sensors**: they are supplied from VSYS (3.0–5 V). A pressure sensor or flow meter that needs a stable 5 V requires a dedicated boost converter.
5. **Strapping pins**: IO9 now only carries BOOT. IO15 is still V4_IN1 and sees the DRV8833 internal pull-down at boot: verify it on the prototype.
6. **Battery connector**: Q2 protects against a reversed battery, but check the polarity of your battery's JST plug anyway (it is not standardised).
7. Check the orientation of the JST connectors (latch side) and of the USB-C connector in the 3D viewer.
8. Silkscreen: passive designators are on F.Fab only; a few overlaps remain and are cleaned up during routing.

## 3D models

Every footprint points to a STEP model, so the 3D viewer and the STEP export show the complete board:

- standard parts use `${KICAD10_3DMODEL_DIR}/<lib>.3dshapes/<name>.step` from the KiCad 10 library (the old KiCad 6/7 `.wrl` paths no longer resolve);
- **U1** (ESP32-C6-MINI-1) uses `3dmodels/ESP32-C6-MINI-1.step`, taken from the Espressif KiCad library (espressif/kicad-libraries), with offset (-6.55, -5.6, 0.5) mm to match the KiCad `RF_Module:ESP32-C6-MINI-1` footprint origin;
- **U4–U6** (DRV8833, HTSSOP-16) use the generic `HTSSOP-16-1EP_4.4x5mm_P0.65mm_EP3.4x5mm.step`: the mask variant only changes the pads, not the package body. Their thermal vias are 0.3 mm (the library footprint uses 0.2 mm, below the board minimum);
- **J1** (USB-C HRO TYPE-C-31-M-12): the official KiCad library has no STEP for this part, so J1 uses the GCT USB4105 16P model, which has the same pegs, shell tabs and origin (within 0.03 mm);
- JP1 (solder jumper) and H1–H4 (mounting holes) need no model.

Export the board model and a render with `kicad-cli` (KiCad 10):

```
kicad-cli pcb export step --subst-models --include-tracks --include-zones --include-silkscreen --include-soldermask -o WaterDispenser.step WaterDispenser.kicad_pcb
kicad-cli pcb render --side top --quality high --width 1600 --height 1200 -o WaterDispenser_top.png WaterDispenser.kicad_pcb
```

## License

The hardware design in this folder is released under the [CERN Open Hardware Licence Version 2 – Strongly Reciprocal](LICENSE) (CERN-OHL-S-2.0).
