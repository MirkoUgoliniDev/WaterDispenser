# CLAUDE.md (Case)

Rules for the enclosure of the WaterDispenser board. Reply in Italian; code comments in English.

- `case.py` is the only source of every dimension: change the parameters at the top, never the STL/STEP files by hand.
- Regenerate with `"C:\Program Files\FreeCAD 26.3\bin\freecadcmd.exe" Case\case.py` and then `python Case\render.py`. After every change every line of `out/checks.txt` must read `0.000 mm3`, and `out/` must be committed together with `case.py`.
- Coordinates: parameters use board x/y as in KiCad (origin at the board top-left corner, y down) and Z from the inner floor; FreeCAD uses Y = -y.
- If the board outline, mounting holes, connectors, antenna position or component heights change in `PCB/`, update the parameters here and rerun the checks (the board STEP is re-exported automatically when the PCB is newer).
- The box must stay water resistant: every new opening needs a gland, a sealed bulkhead or a plug, and must be documented in `README.md`.
- Keep metal (screws, inserts) at least about 10 mm from the ESP32-C6 antenna, and the battery out from under it.
- `build/` is not committed.
