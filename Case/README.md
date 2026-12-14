# WaterDispenser enclosure

Water-resistant 3D-printed enclosure for the controller board (PCB rev 0.2, 60 x 42 mm).

![preview](out/preview.png)

| File | Content |
| ---- | ------- |
| `case.py` | Parametric model (FreeCAD Python, headless). Single source of every dimension |
| `render.py` | Writes `out/preview.png` from the meshes made by `case.py` |
| `out/WaterDispenser_case_base.stl`, `..._lid.stl` | Ready to slice, already in print orientation |
| `out/WaterDispenser_case_base.step`, `..._lid.step` | Same parts for CAD |
| `out/checks.txt` | Collision report against the board 3D model |
| `build/` | Board STEP, assembly STEP and preview meshes (not committed, regenerated) |

## Build

```
"C:\Program Files\FreeCAD 26.3\bin\freecadcmd.exe" Case\case.py
python Case\render.py
```

`case.py` exports the board STEP with `kicad-cli` (KiCad 10) when the PCB is newer than the cached copy, then checks that board, battery, base, lid and gland nuts do not overlap. Every line of `out/checks.txt` must read `0.000 mm3`.

## Design

- **Size**: 92.8 x 81.7 x 50.5 mm box, 118.8 mm wide with the wall-mount ears. Walls 4.4 mm, floor 3 mm, lid 3.5 mm.
- **Seal**: groove on the wall top (2.4 x 1.5 mm) for a **2 mm silicone cord** (about 25 % squeeze); the lid has an alignment skirt inside the walls and is held by **4 countersunk M3 screws** into heat-set inserts in the corner columns.
- **Cable glands**: holes for **M12x1.5 IP68 glands** (cable 3–6.5 mm, nut 15 mm AF): 5 on the bottom wall for the valves (3 low, 2 high, staggered) and 2 on the right wall for flow meter (J9) and pressure sensor (J10). Recommended cable: round sheathed, 4–5 mm outside diameter (2 x 0.5 mm² for the valves, 3 cores for the sensors). Mount the box with the glands facing down. Optional gland for J3 VM_EXT on the left wall: `GLANDS_LEFT`.
- **Board**: on 4 standoffs 13.5 mm high with M3 heat-set inserts (holes 4.0 mm). Above the board there are 28.9 mm for the mated JST XH plugs and the cable bends.
- **Battery**: bay under the board for a 1S LiPo pouch 103450 with protection board (about 2000 mAh; room for up to 10.5 x 34 x 53 mm, protection board and wires included), held by 4 corner ribs plus a foam pad. Put kapton tape on the board bottom: the THT pins end 1.2 mm above the battery. The bay is placed so that the battery stays almost entirely outside the area under the ESP32-C6 antenna.
- **Antenna**: no metal near the module antenna; the nearest lid screw is about 16 mm away (use a nylon screw there if the range is poor).
- **No openings** for USB-C, buttons and LED by default: open the lid to flash, charge or reset. `USB_OPENING = True` adds an opening on the left wall, to be closed with a sealed bulkhead or plug.

## Printing

- Material: **PETG** or **ASA** (water, UV). Not PLA.
- Base open side up, lid top face down (as exported): no supports needed.
- For water tightness: at least 4 perimeters, 5 top/bottom layers, 0.2 mm layers; a coat of clear varnish or epoxy on the outside helps on long immersion-free outdoor use.
- Hardware: 8 M3 heat-set inserts (OD 4.6, length 5.7), 4 M3x8 countersunk (lid), 4 M3x6 pan head (board), 7 M12x1.5 glands with nut, 2 mm silicone cord about 335 mm long, 4 screws for the ears (hole 4.5 mm).

The enclosure is splash and rain resistant (IP65 class as a target) when printed and assembled as above; a printed box is not rated for immersion.
