"""Rough mock-up of the CTD probe in a Blue Robotics 2" enclosure (Fusion 360 script).

Creates a new design with:
  - the acrylic tube and the two aluminium flange caps (4x M10 each);
  - the main board and the extension board, imported from KiCad STEP files;
  - a battery (3 cells of 18650 in a triangle by default);
  - the Bar30, the cable penetrators and the probes under the bottom cap.

It is a sizing aid, not a drawing: every dimension marked CHECK is an
estimate and must be replaced by the value of the real part.
Units below are millimetres.

Run it from Fusion: Utilities > Add-Ins > Scripts and Add-Ins > "+" next to
"My Scripts", select this folder, then Run.
"""

import math
import os
import traceback

import adsk.core
import adsk.fusion

# --------------------------------------------------------------------------
# Parameters (mm)
# --------------------------------------------------------------------------
TUBE_ID = 50.8          # 2" series inside diameter
TUBE_OD = 57.2          # CHECK: outside diameter of the acrylic tube
TUBE_LEN = 300.0        # tube length

CAP_PLUG = 19.0         # CHECK: length of the flange cap that goes inside the tube
CAP_FLANGE = 8.0        # CHECK: thickness of the cap outside the tube
CAP_OD = 66.0           # CHECK: outside diameter of the cap
HOLE_R = 16.0           # CHECK: radius of the circle of the 4 M10 holes

PEN_IN_LEN = 15.0       # CHECK: length of a penetrator inside the enclosure
PEN_OUT_D, PEN_OUT_LEN = 14.0, 20.0   # CHECK: penetrator outside the cap
BAR30_D, BAR30_LEN = 25.0, 12.0       # CHECK: Bar30 head outside the cap

BOARD_GAP = 14.0        # distance between the planes of the two boards
BOARD_MARGIN = 5.0      # space between the inside penetrators and the boards

CELL_D, CELL_LEN = 18.6, 65.2   # 18650 cell; replace with your battery
BATTERY_MARGIN = 10.0

PROBE_DROP = 40.0       # space between the cap and the top of the probes (support)
# (name, diameter, length) for the probes under the bottom cap, CHECK all
PROBES = [
    ("Probe EC K1.0", 12.0, 145.5),
    ("Probe RTD PT-1000", 6.0, 100.0),
    ("Probe DO", 16.0, 120.0),
]

MODELS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "models")
BOARDS = [
    ("Main board", "main_board_v1.step", -BOARD_GAP / 2),
    ("Extension board", "extension_board.step", BOARD_GAP / 2),
]


def cm(v):
    """Fusion's API works in centimetres."""
    return v / 10.0


class Builder:
    def __init__(self, root):
        self.root = root

    def _component(self, name):
        occ = self.root.occurrences.addNewComponent(adsk.core.Matrix3D.create())
        occ.component.name = name
        return occ

    def cylinder(self, name, d, z0, length, x=0.0, y=0.0, d_in=None, opacity=None):
        occ = self._component(name)
        comp = occ.component
        sk = comp.sketches.add(comp.xYConstructionPlane)
        centre = adsk.core.Point3D.create(cm(x), cm(y), 0)
        sk.sketchCurves.sketchCircles.addByCenterRadius(centre, cm(d / 2))
        if d_in:
            sk.sketchCurves.sketchCircles.addByCenterRadius(centre, cm(d_in / 2))
            prof = next(p for p in sk.profiles if p.profileLoops.count == 2)
        else:
            prof = sk.profiles.item(0)
        ext = comp.features.extrudeFeatures
        inp = ext.createInput(prof, adsk.fusion.FeatureOperations.NewBodyFeatureOperation)
        inp.setOneSideExtent(
            adsk.fusion.DistanceExtentDefinition.create(adsk.core.ValueInput.createByReal(cm(length))),
            adsk.fusion.ExtentDirections.PositiveExtentDirection,
        )
        inp.startExtent = adsk.fusion.OffsetStartDefinition.create(
            adsk.core.ValueInput.createByReal(cm(z0)))
        feat = ext.add(inp)
        if opacity is not None:
            for body in feat.bodies:
                try:
                    body.opacity = opacity
                except Exception:
                    pass
        return occ

    def step(self, name, path, x_target, z_start):
        app = adsk.core.Application.get()
        before = self.root.occurrences.count
        opts = app.importManager.createSTEPImportOptions(path)
        app.importManager.importToTarget(opts, self.root)
        if self.root.occurrences.count == before:
            raise RuntimeError("Import failed: " + path)
        occ = self.root.occurrences.item(self.root.occurrences.count - 1)
        occ.component.name = name

        # Board lies in XY with its thickness along Z. Put its long side
        # along the tube axis (Z) and its face towards X.
        bb = occ.boundingBox
        dx = bb.maxPoint.x - bb.minPoint.x
        dy = bb.maxPoint.y - bb.minPoint.y
        X, Y, Z = (adsk.core.Vector3D.create(*v) for v in ((1, 0, 0), (0, 1, 0), (0, 0, 1)))
        long_axis, short_axis = (X, Y) if dx >= dy else (Y, X)
        normal = long_axis.crossProduct(short_axis)
        minus_x = adsk.core.Vector3D.create(-1, 0, 0)
        o = adsk.core.Point3D.create(0, 0, 0)
        m = adsk.core.Matrix3D.create()
        m.setToAlignCoordinateSystems(o, long_axis, short_axis, normal, o, Z, Y, minus_x)
        occ.transform = m

        bb = occ.boundingBox
        length = (bb.maxPoint.z - bb.minPoint.z) * 10
        move = adsk.core.Vector3D.create(
            cm(x_target) - (bb.maxPoint.x + bb.minPoint.x) / 2,
            -(bb.maxPoint.y + bb.minPoint.y) / 2,
            cm(z_start) - bb.minPoint.z,
        )
        m = occ.transform
        t = m.translation
        t.add(move)
        m.translation = t
        occ.transform = m
        bb = occ.boundingBox
        width = (bb.maxPoint.y - bb.minPoint.y) * 10
        thick = (bb.maxPoint.x - bb.minPoint.x) * 10
        return length, width, thick


def run(context):
    ui = None
    try:
        app = adsk.core.Application.get()
        ui = app.userInterface
        doc = app.documents.add(adsk.core.DocumentTypes.FusionDesignDocumentType)
        doc.name = "CTD mock-up BR 2in"
        design = adsk.fusion.Design.cast(app.activeProduct)
        design.designType = adsk.fusion.DesignTypes.DirectDesignType
        b = Builder(design.rootComponent)

        # Enclosure: z = 0 is the bottom end of the tube
        b.cylinder("Tube acrylic", TUBE_OD, 0, TUBE_LEN, d_in=TUBE_ID, opacity=0.25)
        b.cylinder("Bottom cap (plug)", TUBE_ID, 0, CAP_PLUG)
        b.cylinder("Bottom cap (flange)", CAP_OD, -CAP_FLANGE, CAP_FLANGE)
        b.cylinder("Top cap (plug)", TUBE_ID, TUBE_LEN - CAP_PLUG, CAP_PLUG)
        b.cylinder("Top cap (flange)", CAP_OD, TUBE_LEN, CAP_FLANGE)

        # Bottom cap: Bar30 + 3 penetrators on the M10 hole circle
        holes = [(HOLE_R * math.cos(math.radians(a)), HOLE_R * math.sin(math.radians(a)))
                 for a in (45, 135, 225, 315)]
        bx, by = holes[0]
        b.cylinder("Bar30", BAR30_D, -CAP_FLANGE - BAR30_LEN, BAR30_LEN, bx, by)
        for i, (x, y) in enumerate(holes):
            b.cylinder("Inside part %d" % (i + 1), 10.0, CAP_PLUG, PEN_IN_LEN, x, y)
        for (name, d, length), (x, y) in zip(PROBES, holes[1:]):
            b.cylinder("Penetrator " + name[6:], PEN_OUT_D, -CAP_FLANGE - PEN_OUT_LEN, PEN_OUT_LEN, x, y)
            top = -CAP_FLANGE - PROBE_DROP
            b.cylinder(name, d, top - length, length, x * 1.3, y * 1.3)

        # Boards
        z_boards = CAP_PLUG + PEN_IN_LEN + BOARD_MARGIN
        report = []
        z_end = z_boards
        for name, fname, x in BOARDS:
            path = os.path.normpath(os.path.join(MODELS, fname))
            length, width, thick = b.step(name, path, x, z_boards)
            z_end = max(z_end, z_boards + length)
            # width available at distance x from the axis of the tube
            chord = 2 * math.sqrt(max(0.0, (TUBE_ID / 2) ** 2 - x ** 2))
            report.append("%s: %.0f x %.0f mm, %.0f mm thick with parts; "
                          "room at %.0f mm from the axis: %.0f mm%s"
                          % (name, length, width, thick, x, chord,
                             "" if width <= chord else "  -> DOES NOT FIT"))

        # Battery: 3 cells in a triangle above the boards
        z_bat = z_end + BATTERY_MARGIN
        r = CELL_D / math.sqrt(3)
        for i, a in enumerate((90, 210, 330)):
            b.cylinder("Battery cell %d" % (i + 1), CELL_D, z_bat, CELL_LEN,
                       r * math.cos(math.radians(a)), r * math.sin(math.radians(a)))

        used = z_bat + CELL_LEN + BATTERY_MARGIN
        free = TUBE_LEN - CAP_PLUG - used
        report.append("Length used inside: %.0f mm, still free: %.0f mm%s"
                      % (used - CAP_PLUG, free, "" if free >= 0 else "  -> TOO SHORT"))
        app.activeViewport.fit()
        ui.messageBox("\n".join(report), "CTD mock-up")
    except Exception:
        if ui:
            ui.messageBox("Failed:\n{}".format(traceback.format_exc()))
