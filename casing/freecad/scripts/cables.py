"""Routes of the cables: HARNESSES[name] = [(wire, colour, diameter, bend, points)].

Points are in the assembly (Z = axis of the tube), corners are rounded with
the radius "bend". Indicative routes: leave slack when cutting real wires.
"""
import math

import Part
from FreeCAD import Vector

import params as p
import part_shapes as pp

RED, BLACK, YELLOW = (0.85, 0.10, 0.10), (0.10, 0.10, 0.10), (0.95, 0.80, 0.10)
GREEN, BLUE, WHITE = (0.10, 0.60, 0.25), (0.15, 0.35, 0.85), (0.92, 0.92, 0.92)
JACKET, ORANGE = (0.22, 0.22, 0.25), (0.95, 0.45, 0.10)

WIRE, CABLE = 1.2, 5.0      # CHECK: outside diameters
PEN_IN = p.THREAD_LEN - p.CAP_OUT           # inner end of a penetrator
PEN_OUT = -p.CAP_OUT - p.PEN_LEN            # outer end
MAIN_END = p.MAIN_END
HEADER = p.STACK_X + 2 * p.PCB_T + p.BOARD_GAP + 8.7         # end of the headers of the extension board
SMA_X, SMA_Z = p.CARRIER_X + 2.3, p.CARRIER_Z + p.CARRIER[1] + 19.5     # cable of the angled plug, CHECK
SMA_END = 9.0
SIDE = 20.9                                 # y of the wires beside the extension board
FIELD = p.EXT_Z + 0.8                       # mouth of the GPIO terminals
LEFT = -15.7                                # y of the headers on the left edge
FUSE = (-13.4, 3.2, 199.0, 221.0)           # x, y, lower and upper ends
FUSE_D = 5.6
SWITCH_ANGLE = 225
COAX_DO = 2.6                               # Atlas datasheet
JST_X, JST_Z = p.STACK_X - 2.3, 44.5        # wire side of the plug in CONN_UART1, CHECK
DO_PIN, DO_DATA = p.DO_X + 4.5, p.DO_Z + p.EZO_SIZE[1] - 1.2    # pins of the EZO-DO


def jst_y(n):
    """Pin n of CONN_UART1: 1 GND, 4 RXA, 5 TXA, 6 3.3 V."""
    return p.STACK_Y + 11.5 + 3.125 - 1.25 * (n - 1)


def polar(r, a, z):
    return r * math.cos(math.radians(a)), r * math.sin(math.radians(a)), z


def outside(probe, down, tip=p.PROBE_TIP):
    """From the top of a probe, over, down along the tube, up in its penetrator."""
    def route(penetrator):
        d, length, a = probe
        r, top = pp.probe_axis(d), tip + length
        return [polar(r, a, top), polar(r, a, top + 30), polar(45, down, top + 30), polar(45, down, -60),
                polar(p.HOLE_R, penetrator, -60), polar(p.HOLE_R, penetrator, PEN_OUT)]
    return route


def main_y(kx):
    return p.STACK_Y + kx       # KiCad x -> y in the assembly


back = -13.5                    # x of the connectors on the back of the main board
pin = p.CARRIER_X + 2.8                      # pins of the carrier board
rows = p.RTD_Z + 1.2, p.RTD_Z + p.EZO_SIZE[1] - 1.2     # pins of the EZO-RTD
low = MAIN_END - p.MAIN_L + 1.0             # their mouth, at its lower end
pin_lo = p.BATTERY_Z + (p.HOLDER_LEN + p.HOLDER_PLAY) / 2 - 36.25
pin_hi = pin_lo + 72.5
xp, yp = p.HOLDER_X - 0.7, 9.9              # pins of the battery holder
sx, sy, _ = polar(p.HOLE_R, SWITCH_ANGLE, 0)
switch_in = p.TUBE_LEN + p.CAP_OUT - p.THREAD_LEN
fx, fy, f0, f1 = FUSE

HARNESSES = {
    "battery": [
        ("series link", ORANGE, WIRE, 2, [(xp, -yp, pin_hi), (xp - 1.3, -yp, pin_hi), (xp - 1.3, yp, pin_hi), (xp, yp, pin_hi)]),
        ("+ to fuse", RED, WIRE, 2, [(xp, yp, pin_lo), (xp - 2.6, yp, pin_lo), (fx, fy, pin_lo + 6), (fx, fy, f0)]),
        ("+ fuse to switch", RED, WIRE, 4, [(fx, fy, f1), (fx, fy, 270), (sx - 1.5, sy + 1.5, 276), (sx - 1.5, sy + 1.5, switch_in)]),
        ("+ switch to board", RED, WIRE, 4, [
            (sx + 1.5, sy - 1.5, switch_in), (sx + 1.5, sy - 1.5, 273), (fx, -1.5, 266), (fx, -1.5, 166.5),
            (-6.6, main_y(5.8), 164), (-6.6, main_y(5.8), MAIN_END - 0.6)]),
        ("- to board", BLACK, WIRE, 2, [
            (xp, -yp, pin_lo), (xp - 2.6, -yp, pin_lo), (fx, -4.2, 177), (fx, -4.2, 164.5),
            (-6.6, main_y(3.2), 162), (-6.6, main_y(3.2), MAIN_END - 0.6)]),
    ],
    "conductivity": [
        ("cable", JACKET, CABLE, 14, outside(p.EC, 145)(135)),
        ("coax", JACKET, 3.0, 5, [polar(p.HOLE_R, 135, PEN_IN), polar(p.HOLE_R, 135, 18), (-8, 8.5, 23.5), (17, 9, 25), (17, 9, 110),
                                  (SMA_X, 14.5, 124), (SMA_X, 14.5, SMA_Z), (SMA_X, SMA_END, SMA_Z)]),
        ("3.3 V", RED, WIRE, 1.2, [(pin, p.CARRIER_Y + 5.1, 97), (pin, p.CARRIER_Y + 5.1, 95.6), (8.2, p.CARRIER_Y + 7, 95.6), (8.2, SIDE, 95.6),
                                   (8.2, SIDE, 46.8), (8.2, 19.0, 46.8)]),
        ("GND", BLACK, WIRE, 1.2, [(pin, p.CARRIER_Y, 97), (pin, p.CARRIER_Y, 94), (6.8, p.CARRIER_Y + 2, 94), (6.8, SIDE, 94),
                                   (6.8, SIDE, 62.0), (6.8, 19.0, 62.0)]),
        ("RX", GREEN, WIRE, 2, [(pin, p.CARRIER_Y - 5.1, 97), (pin, p.CARRIER_Y - 5.1, 58), (14.4, -10.1, 46), (14.4, -10.1, 28.3),
                                (7, 17.9, 28.3), (7, 17.9, FIELD)]),
        ("TX", BLUE, WIRE, 2, [(pin, p.CARRIER_Y - 2.5, 97), (pin, p.CARRIER_Y - 2.5, 58), (14.4, -7.5, 46), (14.4, -7.5, 30.2),
                               (7, 15.4, 30.2), (7, 15.4, FIELD)]),
    ],
    "temperature": [
        ("cable", JACKET, CABLE, 14, outside(p.TEMPERATURE, 208)(225)),
        ("sheath", JACKET, 4.0, 3, [polar(p.HOLE_R, 225, PEN_IN), polar(p.HOLE_R, 225, 19)]),
        ("PRB", YELLOW, WIRE, 2, [(-9.2, -10, 19), (-9.2, -10, 22), (15.8, 2.4, 23.5), (15.8, 2.4, 46), (7.5, 4.2, 52), (7.5, 4.2, 86),
                                  (5.5, p.RTD_Y - 2.5, 88), (5.5, p.RTD_Y - 2.5, rows[1])]),
        ("PGND", WHITE, WIRE, 2, [(-10.8, -10, 19), (-10.8, -10, 24), (15.8, 4.2, 25.5), (15.8, 4.2, 44), (7.5, 6, 50), (7.5, 6, 78),
                                  (5.5, p.RTD_Y, 81), (5.5, p.RTD_Y, rows[1])]),
        ("VCC", RED, WIRE, 1.2, [(5.4, p.RTD_Y + 2.5, rows[1]), (5.4, SIDE, rows[1]), (5.4, SIDE, 49.3), (5.4, 19.0, 49.3)]),
        ("GND", BLACK, WIRE, 1.2, [(5.5, p.RTD_Y + 2.5, rows[0]), (4.0, p.RTD_Y + 2.5, rows[0]), (4.0, SIDE, rows[0]), (4.0, SIDE, 64.6), (4.0, 19.0, 64.6)]),
        ("RX", GREEN, WIRE, 2, [(5.5, p.RTD_Y - 2.5, rows[0]), (5.5, p.RTD_Y - 2.5, 48), (14.2, 8.7, 45), (14.2, 8.7, 32.2),
                                (7, 10.3, 32.2), (7, 10.3, FIELD)]),
        ("TX", BLUE, WIRE, 2, [(5.5, p.RTD_Y, rows[0]), (5.5, p.RTD_Y, 48), (14.2, 11.2, 45), (14.2, 11.2, 32.2),
                               (7, 12.8, 32.2), (7, 12.8, FIELD)]),
    ],
    "bar30": [
        (wire, colour, WIRE, 2, [(10 + dx, 10 + dy, PEN_IN), (10 + dx, 10 + dy, 16 + 1.5 * i), (13.5, 6, 16 + 1.5 * i),
                                 (13.5, -11 + 1.2 * i, 16 + 1.5 * i), (13.5, -11 + 1.2 * i, 22.5), (17, y, 28.5 - 0.5 * i),
                                 (17, y, z), (HEADER, LEFT, z)])
        for i, (wire, colour, dx, dy, y, z) in enumerate((
            ("GND", BLACK, 0.9, -0.9, -12.8, 72.9), ("3.3 V", RED, 0.9, 0.9, -11.2, 75.4),
            ("SDA", WHITE, -0.9, -0.9, -9.6, 78.0), ("SCL", GREEN, -0.9, 0.9, -8.0, 80.5)))
    ],
    "oxygen": [
        ("cable", JACKET, COAX_DO, 14, outside(p.OXYGEN, 315, p.OXYGEN_TIP)(315)),
        ("coax", JACKET, COAX_DO, 4, [polar(p.HOLE_R, 315, PEN_IN), polar(p.HOLE_R, 315, 18.6), (-4, -3.2, 18.6)]),
        ("PRB", YELLOW, 1.0, 1, [(-4.7, -3.8, 18.6), (DO_PIN, -2.54, 19.6), (DO_PIN, -2.54, p.DO_Z + 1.2)]),
        ("PGND", WHITE, 1.0, 1, [(-4.7, -2.4, 18.6), (DO_PIN, 0, 19.6), (DO_PIN, 0, p.DO_Z + 1.2)]),
        ("3.3 V", RED, 1.0, 2, [(JST_X, jst_y(6), JST_Z), (-5, jst_y(6), 42.5), (-4.5, 2.54, 38), (-4.5, 2.54, 26),
                                (DO_PIN, 2.54, p.DO_Z + 1.2)]),
        ("RX", GREEN, 1.0, 0.8, [(JST_X, jst_y(5), JST_Z), (DO_PIN, jst_y(5), 41.4), (DO_PIN, -2.54, 41.4), (DO_PIN, -2.54, DO_DATA)]),
        ("TX", BLUE, 1.0, 0.8, [(JST_X, jst_y(4), JST_Z), (DO_PIN, jst_y(4), 42.6), (DO_PIN, 0, 42.6), (DO_PIN, 0, DO_DATA)]),
        ("GND", BLACK, 1.0, 0.8, [(JST_X, jst_y(1), JST_Z), (DO_PIN, jst_y(1), 43.8), (DO_PIN, 2.54, 43.8), (DO_PIN, 2.54, DO_DATA)]),
    ],
}


def tube(points, d, bend):
    """Round wire along the points. Returns (solid, smallest radius, length)."""
    pts = [Vector(*q) for q in points]
    edges, start, smallest = [], pts[0], bend
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        u, v = (a - b).normalize(), (c - b).normalize()
        half = u.getAngle(v) / 2
        if half > math.pi / 2 - 1e-4:
            continue
        room = min((b - a).Length, (c - b).Length) * 0.499
        t = min(bend / math.tan(half), room)
        r = t * math.tan(half)
        smallest = min(smallest, r)
        p1, p2 = b + u * t, b + v * t
        middle = b + (u + v).normalize() * (r / math.sin(half) - r)
        if (p1 - start).Length > 1e-6:
            edges.append(Part.makeLine(start, p1))
        edges.append(Part.Arc(p1, middle, p2).toShape())
        start = p2
    edges.append(Part.makeLine(start, pts[-1]))
    path = Part.Wire(edges)
    ring = Part.Wire(Part.makeCircle(d / 2, pts[0], pts[1] - pts[0]))
    s = path.makePipeShell([ring], True, False)
    if s.ShapeType != "Solid":
        s = Part.Solid(s)
    if s.Volume < 0:
        s.reverse()
    if not s.isValid():
        raise RuntimeError("invalid cable")
    return s, smallest, path.Length


def switch():
    """M10 switch, simplified. CHECK: size, and depth inside the enclosure."""
    return pp.cyl(9, -10, 0).fuse(pp.cyl(6, -18, -9)).fuse(pp.cyl(p.THREAD_D / 2, 0, p.THREAD_LEN)).removeSplitter()


def fuse():
    x, y, z0, z1 = FUSE
    return pp.cyl(FUSE_D / 2, z0, z1, x, y)


def sma_plug():
    """Angled SMA plug crimped on the cable of the EC probe. CHECK: size."""
    top, y = p.CARRIER_Z + p.CARRIER[1], p.CARRIER_Y
    nut = pp.cyl(4.6, top + 4, top + 13, SMA_X, y).cut(pp.cyl(3.15, top, top + 14.3, SMA_X, y))
    body = pp.box(SMA_X - 3.5, SMA_X + 3.5, y - 3.5, y + 3.5, top + 14.3, SMA_Z + 3.5)
    neck = pp.cyl(4.0, top + 12, top + 14.3, SMA_X, y).cut(pp.cyl(3.15, top, top + 14.3, SMA_X, y))
    sleeve = Part.makeCylinder(2.2, SMA_END - y - 3, Vector(SMA_X, y + 3, SMA_Z), Vector(0, 1, 0))
    return nut.multiFuse([body, neck, sleeve])


def jst_plug():
    """JST GH 6-way plug in CONN_UART1, on the back of the main board. CHECK."""
    return pp.box(JST_X - 1.7, JST_X + 1.7, jst_y(6) - 1.8, jst_y(1) + 1.8, JST_Z, MAIN_END - p.MAIN_L + 0.2)
