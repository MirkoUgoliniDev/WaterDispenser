"""Generate JLCPCB manufacturing files for the WaterDispenser board.

Run with the KiCad 10 Python from the PCB/ folder:
    "C:/Program Files/KiCad/10.0/bin/python.exe" tools/jlcpcb_export.py

Output in production/:
    WaterDispenser_gerbers.zip   Gerber + Excellon drill files (upload as "Gerber")
    WaterDispenser_BOM_JLCPCB.csv
    WaterDispenser_CPL_JLCPCB.csv

Connectors are hand-soldered by the user, so J* parts (except the USB-C J1) are left out of BOM and CPL,
together with test pads, mounting holes, the solder jumper and DNP parts.
"""
import csv, os, subprocess, sys, tempfile, zipfile
import pcbnew

KICAD_CLI = r"C:/Program Files/KiCad/10.0/bin/kicad-cli.exe"
BOARD = "WaterDispenser.kicad_pcb"
OUT = "production"

# LCSC part per (value, footprint name). All codes checked on the LCSC/JLCPCB catalogue.
LCSC = {
    ("10k", "R_0603_1608Metric"): "C25804",
    ("100k", "R_0603_1608Metric"): "C25803",
    ("1k", "R_0603_1608Metric"): "C21190",
    ("0R", "R_0603_1608Metric"): "C21189",
    ("5.1k", "R_0603_1608Metric"): "C23186",
    ("2k", "R_0603_1608Metric"): "C22975",
    ("68k", "R_0603_1608Metric"): "C23231",
    ("100nF", "C_0603_1608Metric"): "C14663",
    ("10nF", "C_0603_1608Metric"): "C57112",
    ("1uF", "C_0603_1608Metric"): "C15849",
    ("2.2uF", "C_0603_1608Metric"): "C23630",
    ("1nF", "C_0603_1608Metric"): "C1588",
    ("10uF", "C_0805_2012Metric"): "C15850",          # 25 V X5R
    ("10uF 16V", "C_0805_2012Metric"): "C15850",      # 25 V X5R (rating above 16 V)
    ("4.7uF", "C_0805_2012Metric"): "C1779",          # 25 V X5R
    ("22uF 10V", "C_0805_2012Metric"): "C45783",      # 25 V X5R
    ("100uF 16V", "CP_Elec_6.3x5.8"): "C2887276",     # 6.3x5.4 mm, same land pattern
    ("CHG", "LED_0603_1608Metric"): "C2286",          # red
    ("SS14", "D_SOD-123"): "C2909920",                # SOD-123FL body, fits SOD-123 pads
    ("PTC 1A", "Fuse_1206_3216Metric"): "C70082",     # nSMD100-16V: 1 A hold, 16 V
    ("4.7uH 2A", "L_Bourns-SRN4018"): "C60117",       # SWPA4018S4R7MT 4x4 mm, Isat 2.2 A
    ("DMG2305UX", "SOT-23"): "C5261054",
    ("EN", "SW_Push_1P1T_NO_CK_KMR2"): "C269272",     # KMR221NGLFS
    ("BOOT", "SW_Push_1P1T_NO_CK_KMR2"): "C269272",
    ("FACTORY_RESET", "SW_Push_1P1T_NO_CK_KMR2"): "C269272",
    ("ESP32-C6-MINI-1", "ESP32-C6-MINI-1"): "C5736265",   # -N4
    ("MCP73831-2-OT", "SOT-23-5"): "C424093",
    ("AP2112K-3.3", "SOT-23-5"): "C51118",
    ("DRV8833PWP", "HTSSOP-16-1EP_4.4x5mm_P0.65mm_EP3.4x5mm_Mask2.46x2.31mm_ThermalVias"): "C50506",
    ("USBLC6-2SC6", "SOT-23-6"): "C2827654",
    ("MT3608", "SOT-23-6"): "C84817",
    ("USB-C", "USB_C_Receptacle_HRO_TYPE-C-31-M-12"): "C165948",  # HRO TYPE-C-31-M-12
}

# Connectors assembled by JLCPCB; every other J* is hand-soldered by the user.
ASSEMBLED_CONNECTORS = {"J1"}  # USB-C: fine-pitch SMD, hard to solder by hand

# Rotation offsets between KiCad footprints and JLCPCB reels (footprint name prefix -> degrees).
# Check every part in the JLCPCB placement preview before ordering.
ROT = {"SOT-23": 180, "HTSSOP-": 270, "CP_Elec_": 180}


def excluded(fp):
    ref = fp.GetReference()
    if ref in ASSEMBLED_CONNECTORS:
        return False
    return (ref.startswith(("J", "H", "JP")) or fp.IsDNP() or fp.IsExcludedFromBOM()
            or fp.IsExcludedFromPosFiles())


def main():
    os.makedirs(OUT, exist_ok=True)
    b = pcbnew.LoadBoard(BOARD)

    # Gerbers and drill files, zipped.
    with tempfile.TemporaryDirectory() as tmp:
        layers = "F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts"
        subprocess.run([KICAD_CLI, "pcb", "export", "gerbers", "--layers", layers, "--no-x2",
                        "--subtract-soldermask", "-o", tmp + os.sep, BOARD], check=True)
        subprocess.run([KICAD_CLI, "pcb", "export", "drill", "--format", "excellon",
                        "--excellon-units", "mm", "--excellon-zeros-format", "decimal",
                        "--drill-origin", "absolute", "-o", tmp + os.sep, BOARD], check=True)
        zpath = os.path.join(OUT, "WaterDispenser_gerbers.zip")
        with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
            for f in sorted(os.listdir(tmp)):
                z.write(os.path.join(tmp, f), f)
        print("gerbers:", zpath, len(os.listdir(tmp)), "files")

    # BOM grouped by LCSC code, and CPL.
    groups, cpl, missing = {}, [], []
    for fp in sorted(b.GetFootprints(), key=lambda f: f.GetReference()):
        if excluded(fp):
            continue
        name = fp.GetFPIDAsString().split(":")[-1]
        code = LCSC.get((fp.GetValue(), name))
        if not code:
            missing.append(fp.GetReference())
        g = groups.setdefault((fp.GetValue(), name, code or ""), [])
        g.append(fp.GetReference())
        pos = fp.GetPosition()
        rot = (fp.GetOrientationDegrees() + next((v for k, v in ROT.items() if name.startswith(k)), 0)) % 360
        cpl.append([fp.GetReference(), f"{pcbnew.ToMM(pos.x):.4f}mm", f"{-pcbnew.ToMM(pos.y):.4f}mm",
                    "Top" if fp.GetLayer() == pcbnew.F_Cu else "Bottom", f"{rot:.0f}"])

    with open(os.path.join(OUT, "WaterDispenser_BOM_JLCPCB.csv"), "w", newline="", encoding="utf8") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for (val, name, code), refs in sorted(groups.items(), key=lambda kv: kv[1][0]):
            w.writerow([val, ",".join(refs), name, code])
    with open(os.path.join(OUT, "WaterDispenser_CPL_JLCPCB.csv"), "w", newline="", encoding="utf8") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        w.writerows(cpl)
    print("BOM lines:", len(groups), "placed parts:", len(cpl))
    if missing:
        print("MISSING LCSC:", ", ".join(missing))
        sys.exit(1)


if __name__ == "__main__":
    main()
