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
ax.set_ylim(0, 210)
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

# ------------------------------------------------------------------ RINKO FT
box(10, 112, 48, 40, "RINKO FT", "oxygène + température")
box(200, 134, 87, 18, "CONN_POWER1", "carte principale, JST GH 10 broches")
box(200, 112, 87, 19, "J1", "carte d'extension, bornier")
wire([(58, 140), (200, 140)], RED, "V+", "broche 4, 5 ou 6 : « 12V » = batterie")
wire([(58, 136.5), (200, 136.5)], BLACK, "GND", "broche 8, 9 ou 10 : GND")
wire([(58, 119), (200, 119)], GREEN, "RX", "borne 1 : RS232_OUT_1")
wire([(58, 115), (200, 115)], GREY, "TX", "borne 2 : RS232_IN_1")

# ---------------------------------------------------------------------- EZO
box(10, 78, 48, 24, "Sonde de conductivité", "Atlas Scientific")
box(94, 65, 44, 39, "Circuit EZO-EC", "dans le tube, support à créer")
box(200, 88, 87, 16, "CONN_UART1", "carte principale, au dos, JST GH 6 broches")
box(200, 65, 87, 21, "CONN_GPIO1", "carte principale, au dos, JST GH 12 broches")
wire([(58, 84), (94, 84)], "#383840", "", "", 3.5)
wire([(138, 93), (200, 93)], RED, "VCC", "broche 6 : 3.3V")
wire([(138, 90), (200, 90)], BLACK, "GND", "broche 1 : GND")
wire([(138, 73), (200, 73)], GREEN, "RX", "broche 1 : GPIO_1")
wire([(138, 69), (200, 69)], BLUE, "TX", "broche 2 : GPIO_2")

# -------------------------------------------------------------------- Bar30
box(10, 34, 48, 28, "Bar30", "pression", dashed=True)
box(200, 34, 87, 28, "CONN_SC16IS752", "carte d'extension, connecteur 5 points")
for y, c, a, b in ((50, GREEN, "SCL", "point 2 : SCL"), (46, GREY, "SDA", "point 3 : SDA"),
                   (42, RED, "3.3 V", "point 4 : 3.3V"), (38, BLACK, "GND", "point 5 : GND")):
    wire([(58, y), (200, y)], c, a, b)
ax.text(129, 53.5, "pas encore pris en charge par le firmware", ha="center", fontsize=7, color=ORANGE)

ax.plot([76, 76], [30, 156], color="#666", lw=0.8, ls=(0, (6, 3)))
ax.text(76, 157.5, "passe-câbles M10 (bouchon du bas)", ha="center", fontsize=6.8, color="#444")

box(10, 12, 48, 14, "Sonde de température", "pas d'entrée dans le firmware", dashed=True)
ax.text(64, 25, "À savoir", fontsize=8.5, weight="bold", va="center")
ax.text(64, 21.5,
        "• Ne pas alimenter la RINKO par les bornes « 12V_CONTROLLED » : elles dépendent de GPIO_3, que le firmware n'active pas.\n"
        "• GPIO_1 et GPIO_2 commandent aussi le 3,3 V et le 5 V « CONTROLLED » de la carte d'extension : ne rien brancher dessus.\n"
        "• Couleurs indicatives : suivre les notices de la RINKO, de l'EZO et de la Bar30. Vérifier + et − au multimètre avant de brancher.",
        fontsize=7, va="top", linespacing=1.5)
fig.savefig(OUT)
if os.environ.get("CTD_PREVIEW"):
    fig.savefig(os.environ["CTD_PREVIEW"], dpi=140)
