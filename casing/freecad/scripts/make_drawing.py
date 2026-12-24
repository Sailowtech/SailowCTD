"""Workshop drawing of the probe ring, scale 1:1 on A4: ../drawings.

Plain Python with matplotlib; the dimensions come from part_shapes.py.
"""
import ast
import math
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "drawings", "probe_ring_aluminium.pdf")

D = {}
with open(os.path.join(HERE, "part_shapes.py"), encoding="utf8") as f:
    for node in ast.parse(f.read()).body:
        if isinstance(node, ast.Assign):
            names = node.targets[0]
            names = names.elts if isinstance(names, ast.Tuple) else [names]
            try:
                values = ast.literal_eval(node.value)
            except ValueError:
                continue
            for n, v in zip(names, values if len(names) > 1 else [values]):
                D[n.id] = v
RI, RO, H = D["RING_RI"], D["RING_RO"], D["RING_H"]
W, T, GAP = D["SLOT_W"], D["SLOT_DEPTH"], D["RING_GAP"]
TURN = 270 - D["GAP_ANGLE"]             # saw cut drawn at the bottom
SLOTS = sorted((a + TURN) % 360 for a in D["CRADLES"])

fig = plt.figure(figsize=(297 / 25.4, 210 / 25.4))
ax = fig.add_axes([0, 0, 1, 1])
ax.set_xlim(0, 297)
ax.set_ylim(0, 210)
ax.axis("off")
THICK, THIN = dict(color="k", lw=1.4), dict(color="k", lw=0.5)
CX, CY = 88, 118


def pt(r, a, side=0.0):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return CX + r * c - side * s, CY + r * s + side * c


def line(p, q, **k):
    ax.plot([p[0], q[0]], [p[1], q[1]], **k)


def text(x, y, s, size=9, **k):
    ax.text(x, y, s, fontsize=size, **{"ha": "center", "va": "center", **k})


def dim(p, q, label, dx=0.0, dy=0.0, **k):
    ax.annotate("", p, q, arrowprops=dict(arrowstyle="<->", lw=0.6, shrinkA=0, shrinkB=0, mutation_scale=7))
    text((p[0] + q[0]) / 2 + dx, (p[1] + q[1]) / 2 + dy, label, **k)


def leader(p, q, label, **k):
    ax.annotate(label, p, q, fontsize=9, va="center", arrowprops=dict(arrowstyle="->", lw=0.6), **k)


# ---------------------------------------------------------------- front view
half_slot = math.degrees(math.asin(W / 2 / RO))
gap_o, gap_i = (math.degrees(math.asin(GAP / 2 / r)) for r in (RO, RI))
cuts = sorted([(a, half_slot) for a in SLOTS] + [(270, gap_o)])
for (a, ha), (b, hb) in zip(cuts, cuts[1:] + [(cuts[0][0] + 360, cuts[0][1])]):
    arc = [pt(RO, a + ha + (b - hb - a - ha) * i / 60) for i in range(61)]
    ax.plot(*zip(*arc), **THICK)
ax.plot(*zip(*[pt(RI, 270 + gap_i + (360 - 2 * gap_i) * i / 200) for i in range(201)]), **THICK)
edge = math.sqrt(RO ** 2 - (W / 2) ** 2)
for a in SLOTS:
    ax.plot(*zip(pt(edge, a, W / 2), pt(RO - T, a, W / 2), pt(RO - T, a, -W / 2), pt(edge, a, -W / 2)), **THICK)
    line(pt(RI - 4, a), pt(RO + 5, a), color="k", lw=0.4, ls=(0, (12, 3, 2, 3)))
for s in (-1, 1):
    line(pt(math.sqrt(RI ** 2 - GAP ** 2 / 4), 270, s * GAP / 2), pt(math.sqrt(RO ** 2 - GAP ** 2 / 4), 270, s * GAP / 2), **THICK)
line((CX - 5, CY), (CX + 5, CY), **THIN)
line((CX, CY - 5), (CX, CY + 5), **THIN)

x, y = CX, CY + RO + 9                                      # slot width
for s in (-1, 1):
    line((x + s * W / 2, CY + edge + 1), (x + s * W / 2, y + 2), **THIN)
dim((x - W / 2, y), (x + W / 2, y), "%g" % W, dy=4)
text(x + 9, y + 4, "(5 rainures)", ha="left")
x = CX + 24                                                 # slot depth
line((CX + W / 2 + 1, CY + RO - T), (x + 2, CY + RO - T), **THIN)
line((CX + 1, CY + RO), (x + 2, CY + RO), color="k", lw=0.5, ls=":")
line((x, CY + RO + 6), (x, CY + RO - T - 5), color="k", lw=0.6)
text(x + 4, CY + RO + 5, "%g" % T)
y = CY - RO - 9                                             # saw cut
for s in (-1, 1):
    line((CX + s * GAP / 2, CY - RO - 1), (CX + s * GAP / 2, y - 2), **THIN)
line((CX - 8, y), (CX + 8, y), color="k", lw=0.6)
text(CX, y - 5, "%g  (trait de scie, traversant)" % GAP)
R = 17                                                      # 60 degrees
ax.plot(*zip(*[pt(R, 30 + 60 * i / 30) for i in range(31)]), **THIN)
for a in (30, 90):
    line(pt(3, a), pt(RI - 4, a), color="k", lw=0.3)
text(*pt(R + 5, 60), "60°")
text(CX, CY - 17, "6 divisions de 60°\n5 rainures + 1 trait de scie", 8)

# ------------------------------------------------------- section, on the right
SX = 178
for s in (-1, 1):
    ax.add_patch(plt.Rectangle((SX, CY + (RI if s > 0 else -RO)), H, RO - RI, fill=False, hatch="////", lw=1.4))
    line((SX, CY + s * RI), (SX, CY), **THICK)
    line((SX + H, CY + s * RI), (SX + H, CY), **THICK)
line((SX - 6, CY), (SX + H + 6, CY), color="k", lw=0.4, ls=(0, (12, 3, 2, 3)))
for r, off, tol in ((RI, 12, "±0,2"), (RO, 27, "±0,2")):
    for s in (-1, 1):
        line((SX + H + 1, CY + s * r), (SX + H + off + 2, CY + s * r), **THIN)
    dim((SX + H + off, CY - r), (SX + H + off, CY + r), "Ø%g %s" % (2 * r, tol), dx=4, rotation=90)
for x in (SX, SX + H):
    line((x, CY - RO - 1), (x, CY - RO - 11), **THIN)
dim((SX, CY - RO - 9), (SX + H, CY - RO - 9), "%g ±0,2" % H, dy=-4)
text(CX, CY + RO + 24, "Vue de face", 10, weight="bold")
text(SX + H / 2, CY + RO + 24, "Coupe", 10, weight="bold")

# --------------------------------------------------------------------- notes
ax.text(12, 58, "Gamme conseillée (les 2 pièces d'un coup)\n"
        "1. Tour : barre Ø80, aléser Ø%g, tourner Ø%g sur 30 mm de long.\n"
        "2. Fraiseuse, pièce horizontale au diviseur : 5 rainures avec une fraise de %g,\n"
        "    profondeur %g, sur toute la longueur. Tourner de 60° entre chaque.\n"
        "3. Tour ou scie : couper 2 anneaux, dresser à %g mm.\n"
        "4. Fendre chaque anneau (%g mm) dans la 6e division. Casser toutes les arêtes (0,5 mm)."
        % (2 * RI, 2 * RO, W, T, H, GAP), fontsize=8.5, va="top", linespacing=1.45)
ax.add_patch(plt.Rectangle((6, 6), 285, 198, fill=False, lw=1))
ax.add_patch(plt.Rectangle((181, 6), 110, 48, fill=False, lw=1))
ax.text(185, 50, "Bague porte-sondes", fontsize=12, weight="bold", va="top")
ax.text(185, 41, "SailowCTD (Sailowtech)\nQuantité : 2\nMatière : aluminium 6061-T6 ou 6082-T6\n"
        "Finition : anodisation (dure si possible)\nTolérance générale : ±0,2 mm\nÉchelle 1:1 (A4), cotes en mm",
        fontsize=8.5, va="top", linespacing=1.4)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
fig.savefig(OUT)
if os.environ.get("CTD_PREVIEW"):
    fig.savefig(os.environ["CTD_PREVIEW"], dpi=130)
