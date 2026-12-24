"""Wiring diagram of the CTD, A4: ../drawings/wiring.pdf. Plain Python."""
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "drawings", "wiring.pdf")
RED, BLACK, GREEN, GREY, BLUE, ORANGE = "#d11919", "#111111", "#17913c", "#8a8a8a", "#2456d6", "#ee7a10"

fig = plt.figure(figsize=(297 / 25.4, 210 / 25.4))
ax = fig.add_axes([0, 0, 1, 1])
ax.set_xlim(0, 297)
ax.set_ylim(-43, 210)
ax.axis("off")


def box(x, y, w, h, title, sub="", color="#eef2f7", dashed=False):
    ax.add_patch(plt.Rectangle((x, y), w, h, fc=color, ec="k", lw=1, ls="--" if dashed else "-"))
    ax.text(x + w / 2, y + h - 3.6, title, ha="center", va="center", fontsize=8.5, weight="bold")
    if sub:
        ax.text(x + w / 2, y + h - 8, sub, ha="center", va="center", fontsize=6.8, color="#444")


def wire(points, color, left="", right="", lw=1.7):
    ax.plot(*zip(*points), color=color, lw=lw, solid_joinstyle="round")
    for (x, y), label, ha, dx in ((points[0], left, "right", -1.5), (points[-1], right, "left", 1.5)):
        if label:
            ax.text(x + dx, y, label, ha=ha, va="center", fontsize=7.2)


ax.text(10, 202, "SailowCTD : schéma de câblage", fontsize=14, weight="bold", va="center")
ax.text(287, 202, "Batterie 2 × 18650 en série (7,4 V), carte principale v1", fontsize=8, ha="right", va="center")

# ------------------------------------------------------------------- power
box(10, 160, 48, 32, "Boîtier 2 × 18650", "MPD BK-18650-PC4")
box(82, 176, 26, 13, "Fusible", "≈ 1 A")
box(132, 176, 36, 13, "Interrupteur M10", "bouchon du haut")
box(200, 160, 87, 32, "SOURCE1", "carte principale, JST XA 2 broches")
wire([(58, 180), (82, 180)], RED, "+")
wire([(108, 180), (132, 180)], RED)
wire([(168, 180), (200, 180)], RED, "", "broche 1 : +")
wire([(58, 166), (200, 166)], BLACK, "−", "broche 2 : GND")
ax.text(34, 171, "pile 1 (−) reliée à pile 2 (+)", ha="center", fontsize=6.5, color=ORANGE)

# ------------------------------------------------ EZO circuits, extension board
box(10, 122, 48, 24, "Sonde de conductivité", "Atlas Scientific, prise SMA")
box(94, 109, 44, 41, "EZO-EC", "carte isolée Atlas")
wire([(58, 128), (94, 128)], "#383840", "", "", 3.5)
box(10, 78, 48, 22, "Sonde PT-1000", "température, 2 fils")
box(94, 68, 44, 38, "EZO-RTD", "circuit seul, fils soudés")
wire([(58, 87), (94, 87)], ORANGE, "", "PRB")
wire([(58, 82), (94, 82)], GREY, "", "PGND")
box(200, 112, 87, 38, "CONN_POWER1", "carte d'extension, bornier à vis 8 bornes")
box(200, 68, 87, 38, "CONN_GPIO1", "carte d'extension, bornier à vis 9 bornes")
wire([(138, 136), (200, 136)], RED, "VCC", "borne 1 : 3.3V_CONTROLLED")
wire([(138, 131), (200, 131)], BLACK, "GND", "borne 7 : GND")
wire([(138, 116), (180, 116), (180, 92), (200, 92)], GREEN, "RX", "borne 1 : GPIO_4")
wire([(138, 112), (174, 112), (174, 87), (200, 87)], BLUE, "TX", "borne 2 : GPIO_5")
wire([(138, 94), (156, 94), (156, 125), (200, 125)], RED, "VCC", "borne 2 : 3.3V_CONTROLLED")
wire([(138, 89), (162, 89), (162, 120), (200, 120)], BLACK, "GND", "borne 8 : GND")
wire([(138, 79), (200, 79)], GREEN, "RX", "borne 4 : GPIO_7")
wire([(138, 74), (200, 74)], BLUE, "TX", "borne 3 : GPIO_6")

# ----------------------------------------------------------------- Bar30
box(10, 36, 48, 28, "Bar30", "pression")
box(200, 36, 87, 28, "CONN_SC16IS752", "carte d'extension, barrette 5 points")
for y, c, a, b in ((52, GREEN, "SCL", "point 2 : SCL"), (48, GREY, "SDA", "point 3 : SDA"),
                   (44, RED, "3.3 V", "point 4 : 3.3V"), (40, BLACK, "GND", "point 5 : GND")):
    wire([(58, y), (200, y)], c, a, b)

# ------------------------------------------------------- EZO-DO, main board
box(10, 2, 48, 24, "Sonde d'oxygène", "Atlas Scientific, câble coupé")
box(94, -6, 44, 38, "EZO-DO", "circuit seul, fils soudés")
wire([(58, 12), (94, 12)], ORANGE, "", "PRB (âme)")
wire([(58, 6), (94, 6)], GREY, "", "PGND (tresse)")
box(200, -6, 87, 38, "CONN_UART1", "carte principale (dos), JST GH 6 broches")
for y, c, a, b in ((19, RED, "VCC", "broche 6 : 3.3V"), (13, BLACK, "GND", "broche 1 : GND"),
                   (5, GREEN, "RX", "broche 5 : TXA"), (-1, BLUE, "TX", "broche 4 : RXA")):
    wire([(138, y), (200, y)], c, a, b)

ax.plot([76, 76], [-6, 152.5], color="#666", lw=0.8, ls=(0, (6, 3)))
ax.text(76, 154, "passe-câbles M10 (bouchon du bas)", ha="center", fontsize=6.8, color="#444")

ax.text(10, -12, "À savoir", fontsize=8.5, weight="bold", va="center")
ax.text(10, -15.5,
        "• À faire dans le firmware : UART de l'EZO-EC sur GPIO_4 / GPIO_5, UART de l'EZO-RTD sur GPIO_7 / GPIO_6, GPIO_1 à 1 pour alimenter les EZO, lecture de la Bar30.\n"
        "• GPIO_1, GPIO_2 et GPIO_3 commandent les interrupteurs 3,3 V, 5 V et 12 V de la carte d'extension : ne rien brancher d'autre dessus.\n"
        "• « 12V » est la tension de la batterie : 7,4 V avec 2 piles.\n"
        "• Ne jamais relier la masse de la sonde de conductivité (côté SMA) à la masse des cartes : la carte Atlas les isole.\n"
        "• L'EZO-DO n'est pas isolé : comparer sa mesure avec la sonde de conductivité dans l'eau, puis sans elle.\n"
        "• Couleurs indicatives : suivre les notices des capteurs. Vérifier + et − au multimètre avant de brancher.",
        fontsize=6.6, va="top", linespacing=1.45)
fig.savefig(OUT)
if os.environ.get("CTD_PREVIEW"):
    fig.savefig(os.environ["CTD_PREVIEW"], dpi=140)
