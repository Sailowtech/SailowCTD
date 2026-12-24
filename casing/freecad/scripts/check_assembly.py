"""Look for collisions in CTD_assembly.FCStd and check that everything goes in
the narrowest tube. From a terminal: freecadcmd check_assembly.py
"""
import os
import sys

import FreeCAD as App
import Part

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import params as p  # noqa: E402

doc = App.openDocument(p.ASSEMBLY)
items = [(o.Label, Part.getShape(o)) for o in doc.getObject("CTD").Group if o.TypeId == "App::Link"]
print("%d parts" % len(items))


def common(a, b):
    return sum(x.common(y).Volume for x in a.Solids for y in b.Solids if x.BoundBox.intersect(y.BoundBox))


for i, (na, a) in enumerate(items):
    for nb, b in items[i + 1:]:
        if "Tube" in (na, nb) and ("cap" in na or "cap" in nb):
            continue        # they touch all around
        if a.BoundBox.intersect(b.BoundBox):
            v = common(a, b)
            if v > 0.5:
                expected = "cap" in na + nb and v < 80      # M10 threads
                print("overlap %-22s %-24s %6.1f mm3 %s" % (na, nb, v, "(M10 thread)" if expected else "<---"))
outside = Part.makeCylinder(60, 230, App.Vector(0, 0, 17)).cut(Part.makeCylinder(24, 230, App.Vector(0, 0, 17)))
for name, s in items:
    if name.startswith(("Chassis", "Main", "Extension", "Board", "EZO", "SMA", "JST", "Battery")):
        print("%-28s z %6.1f..%6.1f  %s" % (name, s.BoundBox.ZMin, s.BoundBox.ZMax,
              "fits in 48 mm" if common(s, outside) < 0.01 else "TOO WIDE for 48 mm"))
