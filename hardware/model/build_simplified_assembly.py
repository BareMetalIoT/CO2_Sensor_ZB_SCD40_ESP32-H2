# Simplified 3D model of the CO2 sensor stack (ESP32-H2 SuperMini + SCD40 breakout + 2-pin header).
#
# All parts are plain boxes/cylinders at the real positions, made for the case design and the fit
# check. The vendor models (ESP32-H2 SuperMini from GrabCAD, SCD40 from Sensirion) are NOT included:
# their positions were measured from those models, the geometry here is our own.
#
# Run headless:  freecadcmd build_simplified_assembly.py
# Output:        ../CO2-Sensor_simplified.step  (coordinates as used by ../case/build_case.py)
#
# Coordinate system (mm): ESP PCB back side at Z = 0, components on +Z.
# Header pin 1 (GND) at X 0, Y 0. USB-C points to -Y. The SCD40 breakout hangs below (-Z),
# its sensor faces -Z (towards the back cover of the case).

import os

import FreeCAD as App
import Import
import Part

V = App.Vector
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "CO2-Sensor_simplified.step")
PITCH = 2.54


def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def holes(shape, centers, d, z0, z1):
    for x, y in centers:
        shape = shape.cut(Part.makeCylinder(d / 2, z1 - z0, V(x, y, z0)))
    return shape


# ------------------------------------------------------------------ ESP32-H2 SuperMini
ESP_TOP = 1.16
pads = [(x, -2.55 + PITCH * k) for x in (0.0, 15.24) for k in range(9)]   # 2 x 9 castellated/thru pads
esp_pcb = holes(box(-1.40, 16.60, -4.25, 19.35, 0.0, ESP_TOP), pads, 1.0, -0.1, ESP_TOP + 0.1)

esp_parts = {
    "ESP_PCB": esp_pcb,
    "USB_C": box(3.00, 12.20, -6.22, 1.73, ESP_TOP, 4.53),
    "ESP32_H2": box(5.61, 9.66, 7.51, 11.56, ESP_TOP, 2.01),
    "WS2812_2020": box(5.74, 7.94, 2.73, 4.73, ESP_TOP, 2.02),
    "Button_RST": box(0.62, 5.63, 2.58, 5.58, ESP_TOP, 3.08),
    "Button_BOOT": box(9.47, 14.48, 2.58, 5.58, ESP_TOP, 3.08),
    "Chip_antenna": box(3.92, 9.67, 16.92, 18.92, ESP_TOP, 1.91),
    "Charger_SOT23": box(1.14, 4.04, 6.16, 8.96, ESP_TOP, 2.16),
    "LDO_SOT23": box(0.98, 4.08, 11.01, 14.21, ESP_TOP, 2.26),
    "Crystal_2520": box(11.18, 13.68, 6.09, 8.09, ESP_TOP, 1.87),
    "MOSFET": box(11.67, 14.22, 8.86, 11.86, ESP_TOP, 2.25),
    "Diode_SOD123": box(0.85, 2.55, -2.17, 1.68, ESP_TOP, 2.51),
    "LED_charge": box(1.27, 1.77, -3.64, -2.64, ESP_TOP, 1.50),
    "LED_power": box(13.52, 14.02, -3.64, -2.64, ESP_TOP, 1.50),
}

# ------------------------------------------------------------------ SCD40 breakout (AliExpress module)
SCD_PCB_Z = (-4.05, -2.54)          # PCB back side (sensor side) .. component side
scd_pins = [(0.0, PITCH * k) for k in range(4)]                            # GND, VDD, SCL, SDA
scd_parts = {
    "SCD_PCB": holes(box(-1.91, 20.30, -3.68, 9.53, *SCD_PCB_Z), scd_pins, 1.0, -4.2, -2.4),
    "SCD40_sensor": box(8.16, 18.26, -2.13, 7.97, -10.42, SCD_PCB_Z[0]),   # 10.1 x 10.1 x 6.5 mm, faces -Z
}

# ------------------------------------------------------------------ 2-pin header GND/3V3 between the boards
hdr = {"Header_body": box(-1.27, 1.27, -1.27, 3.81, SCD_PCB_Z[1], 0.0)}
for i, (x, y) in enumerate([(0.0, 0.0), (0.0, PITCH)]):
    hdr["Header_pin%d" % (i + 1)] = box(x - 0.32, x + 0.32, y - 0.32, y + 0.32, -8.89, 3.05)

# ------------------------------------------------------------------ export
doc = App.newDocument("CO2_Sensor_simplified")
objs = []
for name, shp in list(esp_parts.items()) + list(scd_parts.items()) + list(hdr.items()):
    o = doc.addObject("Part::Feature", name)
    o.Shape = shp
    objs.append(o)
doc.recompute()
Import.export(objs, OUT)
print("wrote", os.path.abspath(OUT))
