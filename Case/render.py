"""Render Case/out/preview.png from the meshes written by case.py (build/preview_*.stl).

    python Case/render.py
"""
import os
import struct

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, "build")


def read_stl(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:5] == b"solid" and b"facet" in data[:300]:
        pts = [list(map(float, l.split()[1:4])) for l in data.decode().splitlines()
               if l.strip().startswith("vertex")]
        return np.array(pts).reshape(-1, 3, 3)
    n = struct.unpack("<I", data[80:84])[0]
    a = np.frombuffer(data[84:84 + n * 50], dtype=np.dtype(
        [("n", "<3f4"), ("v", "<9f4"), ("a", "<u2")]))
    return a["v"].reshape(-1, 3, 3).astype(float)


STYLE = {  # name: (face colour, alpha)
    "base": ("#9fb6c8", 0.35),
    "lid": ("#c8d6e0", 0.20),
    "board": ("#2e7d32", 1.0),
    "battery": ("#e0a030", 0.9),
    "glands": ("#555555", 0.6),
}


def shade(tris, rgb):
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12
    light = np.array([0.4, -0.5, 0.75])
    light /= np.linalg.norm(light)
    k = 0.45 + 0.55 * np.abs(n @ light)
    c = np.array(matplotlib.colors.to_rgb(rgb))
    return np.clip(c[None, :] * k[:, None], 0, 1)


def draw(ax, names, elev, azim, title):
    allp = []
    for name in names:
        p = os.path.join(BUILD, "preview_%s.stl" % name)
        if not os.path.exists(p):
            continue
        t = read_stl(p)
        col, alpha = STYLE[name]
        pc = Poly3DCollection(t, facecolors=shade(t, col), alpha=alpha, linewidths=0)
        ax.add_collection3d(pc)
        allp.append(t.reshape(-1, 3))
    pts = np.vstack(allp)
    lo, hi = pts.min(0), pts.max(0)
    c, r = (lo + hi) / 2, (hi - lo).max() / 2
    ax.set_xlim(c[0] - r, c[0] + r)
    ax.set_ylim(c[1] - r, c[1] + r)
    ax.set_zlim(c[2] - r, c[2] + r)
    ax.set_box_aspect((1, 1, 1))
    ax.view_init(elev=elev, azim=azim)
    ax.set_axis_off()
    ax.set_title(title, fontsize=11)


fig = plt.figure(figsize=(14, 7), dpi=130)
draw(fig.add_subplot(1, 2, 1, projection="3d"),
     ["base", "board", "battery", "glands", "lid"], 28, -60,
     "Exploded view: base, board, battery, M12 glands, lid")
draw(fig.add_subplot(1, 2, 2, projection="3d"),
     ["base", "board", "battery", "glands"], 90, -90, "Top view without lid")
plt.tight_layout()
out = os.path.join(HERE, "out", "preview.png")
plt.savefig(out)
print("written", out)
