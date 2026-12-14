"""WaterDispenser enclosure: parametric, splash/water resistant box for PCB rev 0.2.

Run headless with FreeCAD (tested with FreeCAD 26.3):

    "C:\\Program Files\\FreeCAD 26.3\\bin\\freecadcmd.exe" Case\\case.py

Outputs go to Case/out/: base and lid as STL (for slicing) and STEP (for CAD),
an assembly STEP with the board, a preview PNG and a collision report.

Coordinate systems
------------------
* Board coordinates (as in KiCad, relative to the board's top-left corner):
  x to the right, y DOWN, board = [0, 60] x [0, 42] mm.
* Case coordinates (FreeCAD): X = x, Y = -y, Z up. Z = 0 is the top of the
  inner floor. All parameters below use board x/y and case Z.

Design
------
* Base: box with a 2 mm silicone-cord groove on the wall top, 4 corner
  columns with M3 heat-set inserts for the lid, 4 standoffs with M3 inserts
  for the board, a battery bay under the board and holes for M12x1.5 IP68
  cable glands (5 valves on the bottom wall, 2 sensors on the right wall).
* Lid: flat plate with an alignment skirt, held by 4 countersunk M3 screws,
  compressing the cord (about 25 %).
* No openings for USB-C, buttons or LED by default: open the lid to flash,
  charge or reset (see the optional parameters).
"""

import os
import subprocess

import FreeCAD
import Part
import Mesh
import MeshPart

V = FreeCAD.Vector
HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in dir() else os.getcwd()
OUT = os.path.join(HERE, "out")
BUILD = os.path.join(HERE, "build")
PCB = os.path.join(os.path.dirname(HERE), "PCB", "WaterDispenser.kicad_pcb")
KICAD_CLI = r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"

# --------------------------------------------------------------------------
# Parameters (mm)
# --------------------------------------------------------------------------
BOARD_W, BOARD_H, BOARD_T = 60.0, 42.0, 1.6
BOARD_HOLES = [(3.5, 4.0), (56.5, 4.0), (3.5, 38.5), (56.5, 38.5)]  # H1..H4

# Inner cavity in board coordinates. Left: room for the JST PH battery plug.
# Top: the ESP32-C6 antenna overhangs the board by 5.2 mm, plus clearance.
# Right: room for the sensor gland nuts. Bottom: valve gland nuts and cables.
IN_X0, IN_X1 = -11.0, 73.0
IN_Y0, IN_Y1 = -13.4, 59.5

WALL = 4.4            # wall thickness (room for the cord groove)
FLOOR = 3.0           # floor thickness
LID_T = 3.5           # lid plate thickness
R_OUT = 6.0           # outer vertical corner radius
R_IN = 2.0            # inner vertical corner radius
H = 44.0              # inner height, floor top to wall top (lid seat)

STANDOFF_H = 13.5     # board bottom height above the floor (battery + pins)
STANDOFF_R = 3.5
INSERT_D = 4.0        # hole for M3 heat-set inserts (e.g. M3 x 5.7, OD 4.6)
INSERT_DEPTH = 6.5

COL_R = 4.0           # lid screw columns at the inner corners
COL_INSET = 4.0       # column centre distance from the inner walls

GROOVE_W, GROOVE_D = 2.4, 1.5   # for 2.0 mm silicone cord -> ~25 % squeeze
SKIRT_T, SKIRT_H, SKIRT_GAP = 1.6, 3.0, 0.3

LID_SCREW_D = 3.4
CSK_D = 6.4           # M3 countersunk head (ISO 10642) + margin

# Battery bay (LiPo pouch 103450 with protection board: up to 10.5 x 34 x 53 mm), board coordinates.
BATT_L_X, BATT_L_Y, BATT_T = 34.0, 53.0, 10.5   # 103450 incl. protection board
BATT_CX, BATT_CY = 24.0, 18.9   # kept mostly out from under the antenna (x > 39.4)
BATT_CLEAR = 0.6
RIB_T, RIB_LEG, RIB_H = 1.6, 6.0, 6.0

# Cable glands M12x1.5 (cable 3-6.5 mm). Hole for the thread; the nut is
# 15 mm across flats (17.3 mm across corners), modelled as a keep-out.
GLAND_HOLE_D = 12.5
GLAND_NUT_R = 8.7
GLAND_NUT_L = 6.5     # nut + thread inside the wall
GLAND_CAP_R = 9.5     # outside body, for the preview only
GLAND_CAP_L = 22.0
# (x, z) on the bottom wall: 3 low + 2 high, staggered (valves 1..5).
GLANDS_BOTTOM = [(11.0, 11.0), (31.0, 11.0), (51.0, 11.0), (21.0, 29.0), (41.0, 29.0)]
# (y, z) on the right wall: flow meter J9 and pressure sensor J10.
GLANDS_RIGHT = [(9.0, 26.0), (31.0, 26.0)]
# (y, z) on the left wall: optional gland for J3 VM_EXT.
GLANDS_LEFT = []      # e.g. [(8.5, 28.0)]

# Optional openings (they break the seal: fit a sealed bulkhead or plug).
USB_OPENING = False   # rectangular opening for USB-C J1 on the left wall
USB_Y, USB_W, USB_H = 13.0, 13.5, 7.5

# Wall-mount ears (4) at the ends of the left and right walls, on the back plane.
EAR_L, EAR_W, EAR_T, EAR_HOLE = 13.0, 16.0, 4.0, 4.5

# Derived
OUT_X0, OUT_X1 = IN_X0 - WALL, IN_X1 + WALL
OUT_Y0, OUT_Y1 = IN_Y0 - WALL, IN_Y1 + WALL
Z_BOARD = STANDOFF_H
Z_BOARD_TOP = STANDOFF_H + BOARD_T


# --------------------------------------------------------------------------
# Helpers
# --------------------------------------------------------------------------
def rbox(x0, x1, y0, y1, z0, z1, r):
    """Box between board coords x/y (y down) and Z, vertical edges rounded."""
    X0, X1 = x0, x1
    Y0, Y1 = -y1, -y0
    b = Part.makeBox(X1 - X0, Y1 - Y0, z1 - z0, V(X0, Y0, z0))
    if r > 0:
        edges = [e for e in b.Edges
                 if abs(e.Vertexes[0].Point.z - e.Vertexes[1].Point.z) > 1e-6]
        b = b.makeFillet(r, edges)
    return b


def cyl_z(x, y, r, z0, z1):
    return Part.makeCylinder(r, z1 - z0, V(x, -y, z0), V(0, 0, 1))


def cyl_y(x, z, r, y0, y1):
    """Cylinder along board y (case -Y) from y0 to y1."""
    return Part.makeCylinder(r, y1 - y0, V(x, -y0, z), V(0, -1, 0))


def cyl_x(y, z, r, x0, x1):
    return Part.makeCylinder(r, x1 - x0, V(x0, -y, z), V(1, 0, 0))


def fuse_all(shapes):
    s = shapes[0]
    for o in shapes[1:]:
        s = s.fuse(o)
    return s.removeSplitter()


def col_centers():
    c = COL_INSET
    return [(IN_X0 + c, IN_Y0 + c), (IN_X1 - c, IN_Y0 + c),
            (IN_X0 + c, IN_Y1 - c), (IN_X1 - c, IN_Y1 - c)]


# --------------------------------------------------------------------------
# Base
# --------------------------------------------------------------------------
def make_base():
    outer = rbox(OUT_X0, OUT_X1, OUT_Y0, OUT_Y1, -FLOOR, H, R_OUT)
    cavity = rbox(IN_X0, IN_X1, IN_Y0, IN_Y1, 0, H + 1, R_IN)
    base = outer.cut(cavity)

    adds = []
    # Lid screw columns.
    for (x, y) in col_centers():
        adds.append(cyl_z(x, y, COL_R, 0, H))
    # Board standoffs.
    for (x, y) in BOARD_HOLES:
        adds.append(cyl_z(x, y, STANDOFF_R, 0, STANDOFF_H))
    # Battery corner ribs (L shaped).
    bx0 = BATT_CX - BATT_L_X / 2 - BATT_CLEAR
    bx1 = BATT_CX + BATT_L_X / 2 + BATT_CLEAR
    by0 = BATT_CY - BATT_L_Y / 2 - BATT_CLEAR
    by1 = BATT_CY + BATT_L_Y / 2 + BATT_CLEAR
    for (cx, sx) in ((bx0, -1), (bx1, 1)):
        for (cy, sy) in ((by0, -1), (by1, 1)):
            xa, xb = sorted((cx, cx + sx * RIB_T))
            ya, yb = sorted((cy, cy + sy * RIB_T))
            # leg along x
            xl0, xl1 = sorted((cx + sx * RIB_T, cx - sx * (RIB_LEG - RIB_T)))
            adds.append(rbox(min(xl0, xa), max(xl1, xb), ya, yb, 0, RIB_H, 0))
            # leg along y
            yl0, yl1 = sorted((cy + sy * RIB_T, cy - sy * (RIB_LEG - RIB_T)))
            adds.append(rbox(xa, xb, min(yl0, ya), max(yl1, yb), 0, RIB_H, 0))
    # Wall-mount ears: four, at the ends of the left and right walls, on the
    # back plane, clear of the gland bodies.
    for side in (-1, 1):
        for ycen in (OUT_Y0 + EAR_W / 2, OUT_Y1 - EAR_W / 2):
            if side < 0:
                ex0, ex1 = OUT_X0 - EAR_L, OUT_X0 + R_OUT
            else:
                ex0, ex1 = OUT_X1 - R_OUT, OUT_X1 + EAR_L
            ear = rbox(ex0, ex1, ycen - EAR_W / 2, ycen + EAR_W / 2,
                       -FLOOR, -FLOOR + EAR_T, 3.0)
            hx = OUT_X0 - EAR_L / 2 if side < 0 else OUT_X1 + EAR_L / 2
            ear = ear.cut(cyl_z(hx, ycen, EAR_HOLE / 2, -FLOOR - 1, EAR_T))
            adds.append(ear)
    base = fuse_all([base] + adds)

    cuts = []
    # Inserts in the columns and standoffs.
    for (x, y) in col_centers():
        cuts.append(cyl_z(x, y, INSERT_D / 2, H - INSERT_DEPTH, H + 1))
    for (x, y) in BOARD_HOLES:
        cuts.append(cyl_z(x, y, INSERT_D / 2, STANDOFF_H - INSERT_DEPTH, STANDOFF_H + 1))
    # Cord groove, centred on the wall.
    m = WALL / 2
    g_out = rbox(IN_X0 - m - GROOVE_W / 2, IN_X1 + m + GROOVE_W / 2,
                 IN_Y0 - m - GROOVE_W / 2, IN_Y1 + m + GROOVE_W / 2,
                 H - GROOVE_D, H + 1, R_IN + m + GROOVE_W / 2)
    g_in = rbox(IN_X0 - m + GROOVE_W / 2, IN_X1 + m - GROOVE_W / 2,
                IN_Y0 - m + GROOVE_W / 2, IN_Y1 + m - GROOVE_W / 2,
                H - GROOVE_D - 1, H + 2, R_IN + m - GROOVE_W / 2)
    cuts.append(g_out.cut(g_in))
    # Gland holes.
    for (x, z) in GLANDS_BOTTOM:
        cuts.append(cyl_y(x, z, GLAND_HOLE_D / 2, IN_Y1 - 1, OUT_Y1 + 1))
    for (y, z) in GLANDS_RIGHT:
        cuts.append(cyl_x(y, z, GLAND_HOLE_D / 2, IN_X1 - 1, OUT_X1 + 1))
    for (y, z) in GLANDS_LEFT:
        cuts.append(cyl_x(y, z, GLAND_HOLE_D / 2, OUT_X0 - 1, IN_X0 + 1))
    if USB_OPENING:
        zc = Z_BOARD_TOP + 1.65
        cuts.append(Part.makeBox(WALL + 2, USB_W, USB_H,
                                 V(OUT_X0 - 1, -USB_Y - USB_W / 2, zc - USB_H / 2)))
    for c in cuts:
        base = base.cut(c)
    return base.removeSplitter()


# --------------------------------------------------------------------------
# Lid (modelled in place, Z from H up)
# --------------------------------------------------------------------------
def make_lid():
    plate = rbox(OUT_X0, OUT_X1, OUT_Y0, OUT_Y1, H, H + LID_T, R_OUT)
    try:
        top = [e for e in plate.Edges
               if abs(e.Vertexes[0].Point.z - (H + LID_T)) < 1e-6
               and abs(e.Vertexes[-1].Point.z - (H + LID_T)) < 1e-6]
        plate = plate.makeFillet(1.2, top)
    except Exception:
        pass
    g = SKIRT_GAP
    s_out = rbox(IN_X0 + g, IN_X1 - g, IN_Y0 + g, IN_Y1 - g, H - SKIRT_H, H + 0.1, R_IN)
    s_in = rbox(IN_X0 + g + SKIRT_T, IN_X1 - g - SKIRT_T, IN_Y0 + g + SKIRT_T,
                IN_Y1 - g - SKIRT_T, H - SKIRT_H - 1, H + 0.2, 0.5)
    skirt = s_out.cut(s_in)
    for (x, y) in col_centers():
        skirt = skirt.cut(cyl_z(x, y, COL_R + 0.4, H - SKIRT_H - 1, H + 0.2))
    lid = plate.fuse(skirt)
    for (x, y) in col_centers():
        lid = lid.cut(cyl_z(x, y, LID_SCREW_D / 2, H - 1, H + LID_T + 1))
        csk_h = (CSK_D - LID_SCREW_D) / 2  # 90 deg countersink
        cone = Part.makeCone(LID_SCREW_D / 2, CSK_D / 2, csk_h,
                             V(x, -y, H + LID_T - csk_h), V(0, 0, 1))
        lid = lid.cut(cone).cut(cyl_z(x, y, CSK_D / 2, H + LID_T, H + LID_T + 1))
    return lid.removeSplitter()


# --------------------------------------------------------------------------
# Keep-outs (gland nuts inside, gland bodies outside) for checks and preview
# --------------------------------------------------------------------------
def gland_keepouts():
    inside, outside = [], []
    for (x, z) in GLANDS_BOTTOM:
        inside.append(cyl_y(x, z, GLAND_NUT_R, IN_Y1 - GLAND_NUT_L, IN_Y1))
        outside.append(cyl_y(x, z, GLAND_CAP_R, OUT_Y1, OUT_Y1 + GLAND_CAP_L))
    for (y, z) in GLANDS_RIGHT:
        inside.append(cyl_x(y, z, GLAND_NUT_R, IN_X1 - GLAND_NUT_L, IN_X1))
        outside.append(cyl_x(y, z, GLAND_CAP_R, OUT_X1, OUT_X1 + GLAND_CAP_L))
    for (y, z) in GLANDS_LEFT:
        inside.append(cyl_x(y, z, GLAND_NUT_R, IN_X0, IN_X0 + GLAND_NUT_L))
        outside.append(cyl_x(y, z, GLAND_CAP_R, OUT_X0 - GLAND_CAP_L, OUT_X0))
    return inside, outside


def battery_shape():
    return rbox(BATT_CX - BATT_L_X / 2, BATT_CX + BATT_L_X / 2,
                BATT_CY - BATT_L_Y / 2, BATT_CY + BATT_L_Y / 2, 0, BATT_T, 1.0)


# --------------------------------------------------------------------------
# Board model (STEP exported from KiCad) for collision checks
# --------------------------------------------------------------------------
def load_board():
    os.makedirs(BUILD, exist_ok=True)
    step = os.path.join(BUILD, "board.step")
    if (not os.path.exists(step)
            or os.path.getmtime(step) < os.path.getmtime(PCB)):
        if not os.path.exists(KICAD_CLI):
            print("kicad-cli not found: board checks skipped")
            return None
        subprocess.run([KICAD_CLI, "pcb", "export", "step", "--subst-models",
                        "-f", "-o", step, PCB], check=True)
    shp = Part.Shape()
    shp.read(step)
    return shp


def board_placed():
    shp = load_board()
    if shp is None:
        return None
    # Find the substrate (largest solid by area in XY) to align exactly.
    solids = shp.Solids
    sub = max(solids, key=lambda s: s.BoundBox.XLength * s.BoundBox.YLength)
    sb = sub.BoundBox
    shp.translate(V(-sb.XMin, -sb.YMax, Z_BOARD - sb.ZMin))
    return shp


# --------------------------------------------------------------------------
# Main
# --------------------------------------------------------------------------
def export_mesh(shape, path):
    mesh = MeshPart.meshFromShape(Shape=shape, LinearDeflection=0.05,
                                  AngularDeflection=0.2, Relative=False)
    mesh.write(path)


def main():
    os.makedirs(OUT, exist_ok=True)
    base = make_base()
    lid = make_lid()
    print("base valid:", base.isValid(), "volume %.1f cm3" % (base.Volume / 1000))
    print("lid  valid:", lid.isValid(), "volume %.1f cm3" % (lid.Volume / 1000))
    bb = base.fuse(lid).BoundBox
    print("outer size incl. ears: %.1f x %.1f x %.1f mm" % (bb.XLength, bb.YLength, bb.ZLength))
    print("box size: %.1f x %.1f x %.1f mm" % (OUT_X1 - OUT_X0, OUT_Y1 - OUT_Y0, FLOOR + H + LID_T))

    # Lid printed top face down: flip it and put it on Z = 0.
    lid_print = lid.copy()
    lid_print.rotate(V(0, 0, H + LID_T / 2), V(1, 0, 0), 180)
    lid_print.translate(V(0, 0, -lid_print.BoundBox.ZMin))
    base_print = base.copy()
    base_print.translate(V(0, 0, FLOOR))

    export_mesh(base_print, os.path.join(OUT, "WaterDispenser_case_base.stl"))
    export_mesh(lid_print, os.path.join(OUT, "WaterDispenser_case_lid.stl"))
    base.exportStep(os.path.join(OUT, "WaterDispenser_case_base.step"))
    lid.exportStep(os.path.join(OUT, "WaterDispenser_case_lid.step"))

    # ---- checks ----
    report = []
    inside, outside = gland_keepouts()
    batt = battery_shape()

    def overlap(a, b):
        try:
            return a.common(b).Volume
        except Exception:
            return -1.0

    report.append("base / lid overlap: %.3f mm3" % overlap(base, lid))
    for i, k in enumerate(inside):
        report.append("gland %d nut vs base (columns, standoffs): %.3f mm3, vs lid %.3f mm3, vs battery %.3f mm3"
                      % (i + 1, overlap(k, base), overlap(k, lid), overlap(k, batt)))
    report.append("battery vs base: %.3f mm3" % overlap(batt, base))

    board = board_placed()
    if board is not None:
        bb = board.BoundBox
        report.append("board model bbox X[%.2f %.2f] Y[%.2f %.2f] Z[%.2f %.2f]"
                      % (bb.XMin, bb.XMax, bb.YMin, bb.YMax, bb.ZMin, bb.ZMax))
        report.append("board vs base: %.3f mm3" % overlap(board, base))
        report.append("board vs lid:  %.3f mm3" % overlap(board, lid))
        report.append("board vs battery: %.3f mm3" % overlap(board, batt))
        for i, k in enumerate(inside):
            report.append("gland %d nut vs board: %.3f mm3" % (i + 1, overlap(k, board)))
        report.append("free height above the tallest part: %.2f mm (lid skirt not counted)"
                      % (H - bb.ZMax))
        report.append("free height above the board top: %.2f mm (mated JST XH plugs need ~12)"
                      % (H - Z_BOARD_TOP))
        Part.makeCompound([base, lid, board]).exportStep(
            os.path.join(BUILD, "WaterDispenser_case_assembly.step"))
    txt = "\n".join(report)
    print(txt)
    with open(os.path.join(OUT, "checks.txt"), "w") as f:
        f.write(txt + "\n")

    # ---- preview data for render.py ----
    os.makedirs(BUILD, exist_ok=True)
    lid_up = lid.copy()
    lid_up.translate(V(0, 0, 30))
    parts = {"base": base, "lid": lid_up, "glands": Part.makeCompound(inside + outside),
             "battery": batt}
    if board is not None:
        parts["board"] = board
    for name, shp in parts.items():
        m = MeshPart.meshFromShape(Shape=shp, LinearDeflection=0.3,
                                   AngularDeflection=0.5, Relative=False)
        m.write(os.path.join(BUILD, "preview_%s.stl" % name))


main()
