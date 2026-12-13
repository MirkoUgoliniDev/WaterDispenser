# WaterDispenser PCB (rev 0.1 – draft)

KiCad project of the controller board. It was generated from `Firmware/main/include/config.h` and must be **reviewed in KiCad before any order**.

| File | Content |
| ---- | ------- |
| `WaterDispenser.kicad_pro` | KiCad project, with the Default (0.25 mm) and Power (supplies and valve outputs) net classes |
| `WaterDispenser.kicad_sch` | Schematic (one A2 sheet) |
| `WaterDispenser.kicad_pcb` | 100 x 75 mm, 2-layer board with placed components and GND planes on both sides. **Not routed yet** |
| `WaterDispenser.kicad_sym` + `sym-lib-table` | Local ESP32-C6-MINI-1 symbol |
| `WaterDispenser.dsn` | Specctra export, for autorouting with Freerouting |
| `3dmodels/` | Local 3D models not shipped with the KiCad 10 library, referenced as `${KIPRJMOD}/3dmodels/...` |

The files are saved in KiCad 7 format: KiCad 10 opens them and converts them on the first save.

## Blocks

- **MCU**: ESP32-C6-MINI-1 (U1), antenna on the top edge with its keep-out area. EN (SW1) and BOOT (SW2) buttons, pull-ups on EN, IO8 and IO9.
- **USB-C** (J1): power and programming through the native USB (IO12/IO13), CC with 5.1k.
- **Li-ion 1S battery** (J2, JST-PH): MCP73831 charger at 500 mA (U2) with charge LED. Load sharing with D1 + Q1 (P-MOS): with USB connected the board runs from VBUS, otherwise from the battery (**VSYS** rail).
- **3.3 V**: AP2112K-3.3 LDO (U3) supplied by VSYS.
- **Battery measurement**: 100k/100k divider on IO2 (factor 2, as in the firmware).
- **Valves**: 3 DRV8833 (U4–U6) with shared nSLEEP on IO4, shared nFAULT with pull-up on IO23. The 5 valves connect to terminals J4–J8.
- **Valve supply (VM)**: through solder jumper JP1. By default (1-2) VM = VSYS; cutting 1-2 and closing 2-3 uses terminal **J3 VM_EXT**, at most 10.8 V (DRV8833 limit).
- **Flow meter** (J9: VSYS, SIG, GND): 10k pull-up to 3.3 V, 1k series and 1 nF to IO3.
- **Pressure sensor** (J10: VSYS, SIG, GND): to IO1 with R14 = 0R and R15 not fitted. For a 0.5–4.5 V sensor fit a divider on R14/R15.
- **Factory reset button** (SW3) on IO14, UART header (J11), 4 M3 holes.

## Differences from the original firmware

- **Valve 3**: the ESP32-C6-MINI-1 has no GPIO10 and GPIO11, so it was moved to **GPIO21/GPIO22**. `config.h` was updated accordingly.
- **DRV8833 nFAULT** now goes to GPIO23. The firmware does not read it yet.

## To do before manufacturing

1. **Routing**: there are no tracks yet, only the ratsnest. Route by hand, or open `WaterDispenser.dsn` with Freerouting and import the `.ses` back (File → Import → Specctra Session). Then refill the zones (B key) and run DRC.
2. **ESP32 footprint**: after opening in KiCad 10, run "Update footprint from library" on U1 (RF_Module:ESP32-C6-MINI-1).
3. **Valve voltage**: check the voltage of your latching valves. Above 4.2 V use VM_EXT; above 10.8 V the DRV8833 is not enough.
4. **Sensors**: they are supplied from VSYS (3.0–5 V). A pressure sensor or flow meter that needs a stable 5 V requires a dedicated boost converter.
5. **Strapping pins**: IO9 (BOOT) is also V2_IN2 and IO15 is V4_IN1. Pull-up R2 ensures a normal boot, but verify it on the prototype.
6. **Missing**: ESD protection on USB, battery reverse-polarity protection, fuse on VM_EXT. Also check the polarity of your battery's JST connector.
7. Check the orientation of the terminals (opening towards the edge) and of the USB/JST connectors in the 3D viewer.

## 3D models

Every footprint points to a STEP model, so the 3D viewer and the STEP export show the complete board:

- standard parts use `${KICAD10_3DMODEL_DIR}/<lib>.3dshapes/<name>.step` from the KiCad 10 library (the old KiCad 6/7 `.wrl` paths no longer resolve);
- **U1** (ESP32-C6-MINI-1) uses `3dmodels/ESP32-C6-MINI-1.step`, taken from the Espressif KiCad library (espressif/kicad-libraries), with offset (-6.55, -5.6, 0.5) mm to match the KiCad `RF_Module:ESP32-C6-MINI-1` footprint origin;
- **U4–U6** (DRV8833, HTSSOP-16) use the generic `HTSSOP-16-1EP_4.4x5mm_P0.65mm_EP3.4x5mm.step`: the mask variant only changes the pads, not the package body;
- **J1** (USB-C HRO TYPE-C-31-M-12) points to the official KiCad model, which is missing from the local KiCad 10 installation: install the full 3D library, or copy the STEP into `3dmodels/`, to see it;
- JP1 (solder jumper) and H1–H4 (mounting holes) need no model.

Export the board model and a render with `kicad-cli` (KiCad 10):

```
kicad-cli pcb export step --subst-models --include-tracks --include-zones --include-silkscreen --include-soldermask -o WaterDispenser.step WaterDispenser.kicad_pcb
kicad-cli pcb render --side top --quality high --width 1600 --height 1200 -o WaterDispenser_top.png WaterDispenser.kicad_pcb
```

## License

The hardware design in this folder is released under the [CERN Open Hardware Licence Version 2 – Strongly Reciprocal](LICENSE) (CERN-OHL-S-2.0).
