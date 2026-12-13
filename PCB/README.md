# WaterDispenser PCB (rev 0.1 – draft)

KiCad project of the controller board. It was generated from `Firmware/main/include/config.h` and must be **reviewed in KiCad before any order**.

| File | Content |
| ---- | ------- |
| `WaterDispenser.kicad_pro` | KiCad project, with the Default (0.25 mm) and Power (supplies and valve outputs) net classes |
| `WaterDispenser.kicad_sch` | Schematic (one A2 sheet) |
| `WaterDispenser.kicad_pcb` | 100 x 75 mm, 2-layer board with placed components and GND planes on both sides. **Not routed yet** |
| `WaterDispenser.kicad_sym` + `sym-lib-table` | Local ESP32-C6-MINI-1 symbol |
| `WaterDispenser.dsn` | Specctra export, for autorouting with Freerouting |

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

## License

The hardware design in this folder is released under the [CERN Open Hardware Licence Version 2 – Strongly Reciprocal](LICENSE) (CERN-OHL-S-2.0).
