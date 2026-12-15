# CO2-Sensor case

Two-part case for the ESP32-H2 SuperMini + SCD40 stack. Print it in white PETG.

| File | Content |
|---|---|
| `build_case.py` | Parametric build (all dimensions at the top), FreeCAD 1.1. Run it in FreeCAD: `exec(open(r"<path>/build_case.py").read())`. It creates Shell and BackCover and exports STEP + STL. |
| `check_fit.py` | Headless check of the case against the stack model, plus all exports: `freecadcmd check_fit.py` |
| `../CO2-Sensor_simplified.step` | Simplified stack model (boxes at the real positions, built by `../model/build_simplified_assembly.py`). The case was designed against the detailed vendor models; the fit check also passes against this simplified model. |
| `CO2-Sensor_Shell.stl`, `CO2-Sensor_BackCover.stl` | **Already in print orientation** (Shell front face down, cover outer face down, both at the origin). In PrusaSlicer, load each file separately, or answer "No" when it asks whether multiple files form one multi-part object. |
| `CO2-Sensor_Case.3mf` | Print plate: both parts in print orientation, side by side, as two separate objects. Open it directly in PrusaSlicer. |
| `CO2-Sensor_Shell.step`, `CO2-Sensor_BackCover.step` | CAD exports in assembly coordinates (match `../CO2-Sensor_simplified.step`) |

Outer size 25.8 × 27.5 × 21.5 mm. The case stands upright with USB-C at the bottom; the LED and buttons face the front, and the cover sits at the back, in front of the sensor.

- **Shell** (print with the front face down, no supports): 1.6 mm walls, 0.2 mm clearance to the PCBs.
  - LED: over the WS2812 the front wall is **0.4 mm** thick (Ø3.2 window), with a light sleeve (Ø2.6 bore) down to 0.3 mm above the LED. Next to the RST button the sleeve is trimmed to clear it.
  - RST (left, GND/3V3 side) and BOOT (right): **Ø2.5 mm** holes with sleeves down to 0.3 mm above the buttons, and a 0.5 mm chamfer outside. Press the buttons with a pin or paper clip.
  - Sunken "CO2" lettering (Arial Bold, 0.6 mm deep, about 20 × 10 mm) above the buttons. It sits on the print bed side, so it needs no supports.
  - Two ribs on the ESP board edges set the Z position of the stack; the walls set X/Y. The left rib is cut away over the soldered pins (GND, 3V3, GPIO12 SDA, GPIO11 SCL; `USED_PIN_Y`), so solder joints and header pin tips cannot tilt the board.
  - The USB-C slot is open to the back so the stack slides in. A pry notch sits at the top rim.
  - Chimney slits: 5 in the bottom wall (air in, past the sensor) and 3 each at the top of the left and right walls (air out). The top face is closed against dust. All slits run vertically in the print and have round ends, so they need no supports.
- **BackCover** (print with the outer face down): a lip with snap bumps clicks into grooves in the side walls. A tab closes the USB slot below the receptacle. It has 4 more round-ended slits that continue the bottom wall slits.
  - 4 posts press on the back of the SCD40 board and 4 on the back of the ESP (above the SCD), clamping the stack against the shell ribs.
  - The cover is closed (the case hangs on a wall). There is 3 mm of air between the sensor and the cover, connected to the bottom and side slits, which reach down into this gap.
  - **Wall mount: 2 keyholes for small steel nails**, 16 mm apart, in the upper half. They are sized for nails with a Ø1.9 shank and a Ø3.8 head. Each has a Ø4.6 entry and a 2.4 mm slot running 4.6 mm upwards, so the head ends up fully behind the lip. The keyholes go right through: behind the 0.8 mm lip the head pocket opens into the 3 mm air gap inside the case. Leave the head about 1 mm off the wall, push the case over the heads and slide it down.

The fit check (2026-11-15) found no overlap between the shell and any part of the assembly. The cover posts touch the boards with nominal zero gap (0.01–0.03 mm into copper/silkscreen). If the stack rattles, increase the post lengths a little in `build_case.py`.
