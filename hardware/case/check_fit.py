# Headless fit check + export:  freecadcmd check_fit.py   (run from hardware/case)
# Builds the case from build_case.py, imports ../CO2-Sensor_simplified.step and reports
# every overlap between the case parts and the PCB assembly.
import os, sys, time
import FreeCAD as App, Part, Import

HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
os.chdir(HERE)
src = open(os.path.join(HERE, "build_case.py")).read().replace("    build()\n", "    pass\n")
exec(compile(src, "build_case.py", "exec"))

t = time.time()
shell, cover = build_shell(), build_cover()
print("built %.1fs  shell valid=%s vol=%.0f  cover valid=%s vol=%.0f" % (
    time.time() - t, shell.isValid(), shell.Volume, cover.isValid(), cover.Volume), flush=True)

ref = Part.Shape()
ref.read(os.path.join(HERE, "..", "CO2-Sensor_simplified.step"))
solids = ref.Solids
print("reference solids:", len(solids), flush=True)


def overlaps(part, name):
    bad = 0
    for i, so in enumerate(solids):
        if part.distToShape(so)[0] > 1e-3:      # cheap reject first
            continue
        v = part.common(so).Volume
        if v > 1e-4:
            bb = so.BoundBox
            print("  %s overlaps solid %d vol=%.4f  bbox %.2f %.2f %.2f .. %.2f %.2f %.2f" % (
                name, i, v, bb.XMin, bb.YMin, bb.ZMin, bb.XMax, bb.YMax, bb.ZMax), flush=True)
            bad += 1
    print("%s: %d overlapping solids" % (name, bad), flush=True)


# only solids whose bbox reaches a case feature are interesting; distToShape handles the rest
overlaps(shell, "Shell")
overlaps(cover, "BackCover")
print("shell/cover overlap vol=%.4f" % shell.common(cover).Volume, flush=True)

doc = App.newDocument("CO2_Sensor_Case_export")
for name, shp in (("Shell", shell), ("BackCover", cover)):
    o = doc.addObject("Part::Feature", name)
    o.Shape = shp
    Import.export([o], os.path.join(HERE, "CO2-Sensor_%s.step" % name))
    import MeshPart
    MeshPart.meshFromShape(Shape=print_orient(name, shp), LinearDeflection=0.01, AngularDeflection=0.1, Relative=False).write(
        os.path.join(HERE, "CO2-Sensor_%s.stl" % name))
# one print plate as 3MF: both parts in print orientation, side by side, separate objects
import Mesh
objs = []
for i, (name, shp) in enumerate((("Shell", shell), ("BackCover", cover))):
    s = print_orient(name, shp)
    s.translate(App.Vector((i - 0.5) * 32.0, 0, 0))
    o = doc.addObject("Part::Feature", name + "_print")
    o.Shape = s
    objs.append(o)
Mesh.export(objs, os.path.join(HERE, "CO2-Sensor_Case.3mf"))
print("exported", flush=True)
