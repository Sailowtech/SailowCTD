"""Assemble the STEP files of ../parts in ../CTD_assembly.FCStd.

In FreeCAD: Macro > Macros... > open this file > Execute. It replaces the
previous assembly. The parts themselves are never modified: to change one,
edit its STEP file (or run make_parts.py) and run this script again.
"""
import math
import os
import sys

import FreeCAD as App
import FreeCADGui as Gui
import Import
import JointObject
import Part
from FreeCAD import Placement, Rotation, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
for m in ("params", "part_shapes", "cables"):
    sys.modules.pop(m, None)
import params as p  # noqa: E402
import part_shapes as pp  # noqa: E402
import cables  # noqa: E402

X, Z = Vector(1, 0, 0), Vector(0, 0, 1)
ALU, STEEL, ORANGE = (0.20, 0.22, 0.26), (0.62, 0.65, 0.70), (0.95, 0.55, 0.15)
GREEN = (0.20, 0.60, 0.35)

doc = App.newDocument("CTD_assembly")
assembly = doc.addObject("Assembly::AssemblyObject", "CTD")
assembly.Type = "Assembly"
joints = assembly.newObject("Assembly::JointGroup", "Joints")
library = doc.addObject("App::DocumentObjectGroup", "Parts")
library.Label = "Parts (STEP files)"


def path(name):
    return os.path.join(p.PARTS, name + ".step")


def load(name, color, transparency=0):
    """A STEP file with a single colour. The assembly only holds links to it."""
    o = doc.addObject("Part::Feature", name)
    shape = Part.Shape()
    shape.read(path(name))
    o.Shape = shape
    o.ViewObject.ShapeColor = color
    o.ViewObject.Transparency = transparency
    library.addObject(o)
    return o


def load_board(name, length):
    """A board from KiCad, with its colours. Returns it with the corner of the
    PCB: back face, left edge, lower end."""
    before = set(doc.Objects)
    Import.insert(path(name), doc.Name)
    new = [o for o in doc.Objects if o not in before]
    roots = [o for o in new if not any(i in new for i in o.InList)]
    if len(roots) != 1:
        raise RuntimeError("%s: %d objects at the top level" % (name, len(roots)))
    roots[0].Label = name
    library.addObject(roots[0])
    for s in Part.getShape(roots[0]).Solids:
        b = s.BoundBox
        if abs(b.XLength - 40) < 0.3 and abs(b.YLength - length) < 0.3 and b.ZLength < 2:
            return roots[0], Vector(b.XMin, b.YMin, b.ZMin)
    raise RuntimeError("PCB not found in " + name)


def add(label, part, base=(0, 0, 0), rotation=None):
    """Put a part in the assembly and lock it there."""
    link = assembly.newObject("App::Link", "Link")
    link.Label = label
    link.LinkedObject = part
    link.Placement = Placement(Vector(*base), rotation or Rotation())
    ground = joints.newObject("App::FeaturePython", "GroundedJoint")
    JointObject.GroundedJoint(ground, link)
    JointObject.ViewProviderGroundedJoint(ground.ViewObject)
    ground.ViewObject.Visibility = False        # hides the red padlock
    return link


def on_circle(r, angle, z):
    return r * math.cos(math.radians(angle)), r * math.sin(math.radians(angle)), z


# ---------------------------------------------------------------- enclosure
exact = os.path.exists(path("blue_robotics_tube_300mm")) and os.path.exists(path("blue_robotics_cap_4xM10"))
tube = load("blue_robotics_tube_300mm" if exact else "simplified_tube", (0.75, 0.88, 0.96), 80)
cap = load("blue_robotics_cap_4xM10" if exact else "simplified_cap", ALU)
UPSIDE_DOWN = Rotation(X, 180)
# the tabs of the caps go in the notches of the tube, at 225 degrees
add("Tube", tube, rotation=Rotation(Z, 45) * Rotation(Vector(0, 1, 0), 90))
add("Bottom cap", cap, (0, 0, p.CAP_PLUG), UPSIDE_DOWN * Rotation(Z, 45))
add("Top cap", cap, (0, 0, p.TUBE_LEN - p.CAP_PLUG), Rotation(Z, 135))

# ----------------------------------------------------------------- fittings
bottom, top = -p.CAP_OUT, p.TUBE_LEN + p.CAP_OUT
add("Bar30 pressure sensor", load("bar30_sensor", (0.85, 0.60, 0.15)), on_circle(p.HOLE_R, 45, bottom))
penetrator = load("penetrator_M10", STEEL)
for label, a in (("conductivity", 135), ("temperature", 225), ("oxygen", 315)):
    add("Penetrator " + label, penetrator, on_circle(p.HOLE_R, a, bottom))
add("Vent plug", load("vent_plug_M10", (0.80, 0.20, 0.18)), on_circle(p.HOLE_R, 45, top), UPSIDE_DOWN)
blank = load("blank_plug_M10", STEEL)
for i, a in enumerate((135, 225, 315), start=1):
    if a != cables.SWITCH_ANGLE:
        add("Blank plug %d" % i, blank, on_circle(p.HOLE_R, a, top), UPSIDE_DOWN)
add("Switch", load("switch_M10", (0.90, 0.45, 0.10)), on_circle(p.HOLE_R, cables.SWITCH_ANGLE, top), UPSIDE_DOWN)

# ------------------------------------------------------ chassis and contents
add("Chassis", load("chassis", ORANGE), (0, 0, p.CAP_PLUG))
KICAD = Rotation(Vector(1, 1, 1), 120)      # KiCad x -> Y, y -> Z, thickness -> X
x_ext = p.STACK_X + p.PCB_T + p.BOARD_GAP
for label, name, length, extra, x, z in (
        ("Main board", "main_board_v1", p.MAIN_L, "main_board_modules", p.STACK_X, p.MAIN_Z),
        ("Extension board", "extension_board", p.EXT_L, "extension_board_terminals", x_ext, p.EXT_Z)):
    board, corner = load_board(name, length)
    at = Vector(x, p.STACK_Y, z)
    add(label, board, at - KICAD.multVec(corner), KICAD)
    add(label + " connectors", load(extra, GREEN), at)
add("Board spacer", load("board_spacer", ORANGE),
    (p.STACK_X + p.PCB_T, p.STACK_Y + 13.0, p.MAIN_END - 79.5))
add("EZO tray", load("ezo_tray", ORANGE))
add("EZO-EC on its carrier", load("ezo_ec_carrier", (0.42, 0.20, 0.58)),
    (p.CARRIER_X, p.CARRIER_Y, p.CARRIER_Z + p.CARRIER[1]), UPSIDE_DOWN)
add("EZO-RTD circuit", load("ezo_rtd_circuit", (0.35, 0.35, 0.40)), (p.RTD_X + p.TRAY_T, p.RTD_Y, p.RTD_Z))
add("EZO-DO circuit", load("ezo_do_circuit", (0.35, 0.35, 0.40)),
    (p.DO_X, 0, p.DO_Z + p.EZO_SIZE[1]), Rotation(Vector(0, 1, 0), 180))
cell = load("battery_cell_18650", (0.20, 0.45, 0.75))
holder_z = p.BATTERY_Z + p.HOLDER_PLAY / 2
add("Battery holder", load("battery_holder_2x18650", (0.15, 0.15, 0.17)), (p.HOLDER_X, 0, holder_z))
for i, side in enumerate((-1, 1), start=1):
    add("Battery cell %d" % i, cell, (p.HOLDER_X + 2.1 + p.CELL_D / 2,
                                      side * (p.HOLDER_W / 2 - 1.0 - p.CELL_D / 2),
                                      holder_z + (p.HOLDER_LEN - p.CELL_LEN) / 2))

# ------------------------------------------------------------------- probes
ring = load("probe_ring_aluminium", (0.80, 0.82, 0.85))
for label, z in (("lower", 20.0), ("upper", 50.0)):
    add("Probe ring " + label, ring, (0, 0, z))
for name, (d, _, a), color in (("conductivity", p.EC, (0.15, 0.45, 0.80)),
                               ("temperature", p.TEMPERATURE, (0.80, 0.80, 0.82)),
                               ("oxygen", p.OXYGEN, (0.90, 0.75, 0.15))):
    add("Probe " + name, load("probe_" + name, color), on_circle(pp.probe_axis(d), a, p.OXYGEN_TIP if name == "oxygen" else p.PROBE_TIP))

# ------------------------------------------------------------------- wiring
add("Fuse", load("fuse", (0.90, 0.90, 0.75)))
add("SMA plug", load("sma_plug", (0.75, 0.62, 0.25)))
add("JST GH plug", load("jst_gh_plug", (0.92, 0.90, 0.82)))
for name, wires in cables.HARNESSES.items():
    part = load("cable_" + name, cables.JACKET)
    colours = []
    if len(part.Shape.Solids) != len(wires):
        raise RuntimeError(name + ": run make_parts.py again")
    for solid, (_, colour, _, _, points) in zip(part.Shape.Solids, wires):
        if not solid.BoundBox.isInside(Vector(*points[0])) and solid.distToShape(Part.Vertex(*points[0]))[0] > 0.1:
            raise RuntimeError(name + ": wires in another order")
        colours += [colour + (1.0,)] * len(solid.Faces)
    part.ViewObject.DiffuseColor = colours
    part.ViewObject.DisplayMode = "Shaded"
    add("Cable " + name, part)

library.ViewObject.Visibility = False
for o in library.Group:
    o.ViewObject.Visibility = False
doc.recompute()
view = Gui.ActiveDocument.ActiveView
view.viewIsometric()
view.fitAll()
doc.saveAs(p.ASSEMBLY)
if os.environ.get("CTD_BATCH"):     # run from a terminal: do not stay open
    App.closeDocument(doc.Name)
    Gui.getMainWindow().close()
