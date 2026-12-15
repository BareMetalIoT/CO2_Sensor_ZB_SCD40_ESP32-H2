# Zigbee CO2 sensor: ESP32-H2 + Sensirion SCD40

A small USB-powered CO2, temperature and humidity sensor for Home Assistant, using **native Zigbee**. There is no WiFi, no cloud and no bridge. It is built from two cheap modules and a 3D-printed case.

This was a low-effort project for me, because Claude did most of the work.

![The sensor in its 3D-printed case](docs/images/CO2-Sensor_with_case.jpg)

## Why

Many CO2 monitors for a few tens of euros don't contain a real CO2 sensor. They have a cheap VOC/MOX gas sensor and *estimate* an "eCO2" value from it. That number follows cooking smells and cleaning agents more than the CO2 in the room.

This project uses the **Sensirion SCD40**, which measures CO2 directly with a photoacoustic (NDIR-type) sensor. I trust Sensirion parts; we use many of their sensors at work, and they have all been reliable. The SCD40 also measures temperature and humidity.

## Features

- CO2 (ppm), temperature and relative humidity, read every 10 s
- **Zigbee 3.0 router** (it is mains-powered, so it also extends the mesh), with standard ZCL clusters:
  - Temperature Measurement (0x0402)
  - Relative Humidity (0x0405)
  - Carbon Dioxide (0x040D)
- Works with **ZHA**, with no quirk needed (tested with the Home Assistant Yellow). Zigbee2MQTT is untested.
- **CO2 traffic light:** every 30 s the on-board RGB LED blinks briefly, green up to 1000 ppm, yellow up to 1400 ppm, red above that.
- **BOOT button** (the right one of the two buttons, seen from the front with USB-C at the bottom):
  - short press: restart
  - hold for 5 s: leave the network and start pairing again
- 3D-printed two-part case with chimney ventilation and keyholes for wall mounting
- Everything is configurable in `menuconfig`: pins, thresholds, LED, temperature offset and channel mask.

## Hardware

| Part | Notes |
|---|---|
| ESP32-H2 SuperMini | ESP32-H2 (RISC-V, 802.15.4 + BLE, no WiFi), 4 MB flash, USB-C, for example [this board on AliExpress](https://www.aliexpress.com/item/1005007941220567.html) |
| SCD40 breakout | for example [this module on AliExpress](https://www.aliexpress.com/item/1005007402021824.html). It has 10 kΩ I2C pull-ups and no voltage regulator. |
| 2-pin header, 2 short wires | GND/3V3 through the header, SDA/SCL as wires |
| USB-C power supply | any phone charger |

**Power the SCD40 from 3V3, not 5V.** The breakout has no regulator, so at 5 V its pull-ups would put 5 V on the ESP's I2C pins.

The SCD40 is specified for 400–2000 ppm.

### Using an SCD41 (400–5000 ppm)

The SCD41 has the same package, pinout, I2C address (0x62) and commands as the SCD40, so the wiring and the driver stay the same. Buy the breakout with an SCD41 fitted; these modules are often sold as "SCD40/SCD41". Then change the firmware in two places:

1. **Reported range**, in `firmware/main/main.c`:
   ```c
   #define CO2_MAX_FRACTION (5000.0f * 1e-6f)   // SCD40: 2000.0f
   ```
   This sets the MaxMeasuredValue attribute of the Zigbee CO2 cluster. Readings are never clipped, so this value only tells Home Assistant the sensor's range. I tested this by breathing towards the SCD40 sensor to trigger an HA automation; the value rose to several thousand ppm.
2. **LED thresholds (optional):** in menuconfig, set `CO2_LED_GOOD_MAX_PPM` / `CO2_LED_WARN_MAX_PPM` if you want the traffic light to use the wider range, for example 1000 / 2000 ppm.

Then build and flash. The device keeps its Zigbee pairing. The SCD41's extra features (single-shot mode, low-power operation) aren't used: the firmware runs both sensors in periodic mode.

### Wiring

The two boards form a stack: the SCD40 breakout sits behind the SuperMini on a 2-pin header.

| SuperMini | SCD40 breakout |
|---|---|
| GND | GND (square pad) |
| 3V3 | VDD |
| GPIO12 | SDA |
| GPIO11 | SCL |

![Assembly model](docs/images/CO2-Sensor.png)

## Firmware

The firmware uses ESP-IDF 5.5 and `espressif/esp-zigbee-lib` 2.1. It's built with PlatformIO, through [pioarduino](https://github.com/pioarduino/platform-espressif32), with `framework = espidf`.

1. Open `CO2-Sensor.code-workspace` (or the `firmware/` folder) in VS Code with the PlatformIO extension.
2. Build. The first build compiles all of ESP-IDF and takes more than 10 minutes.
3. Flash over USB-C.

From the command line, in `firmware/`:

```powershell
pio run                                  # build
pio run -t upload --upload-port COM5     # flash
pio run -t menuconfig                    # "CO2 Sensor Configuration"
python tools/usb_log.py COM5             # serial log (see below)
```

### Serial log over USB: a quirk of this board

After plugging in or pressing RST, the ESP32-H2's USB-Serial/JTAG on this board doesn't send anything to the PC, although the firmware runs and receives data. Sending only works after a reset that is triggered **over USB**, so the USB connection stays up. Tools like `idf.py monitor` usually do such a reset when they open the port, which may be why this is rarely noticed.

`firmware/tools/usb_log.py` resets the chip over USB and then follows the port. After every restart it resets again, so the log keeps running. It keeps the Zigbee pairing. Run it with the Python that comes with PlatformIO, or any Python that has `pyserial`.

After flashing, the chip often stays in the ROM bootloader. `usb_log.py` starts the app from there as well.

### Pairing

1. In Home Assistant, start **Add device** for Zigbee.
2. Power the sensor. A new device searches for a network by itself. To pair it again later, hold BOOT for 5 s.

It shows up as manufacturer `ESP-DIY`, model `CO2-H2-SCD4x`, with three entities: temperature, humidity and carbon dioxide.

### Configuration (menuconfig → "CO2 Sensor Configuration")

| Option | Default | Meaning |
|---|---|---|
| `CO2_I2C_SDA_GPIO` / `CO2_I2C_SCL_GPIO` | 12 / 11 | I2C pins |
| `CO2_POLL_INTERVAL_S` | 10 | sensor poll interval |
| `CO2_TEMP_OFFSET_CENTI_C` | 1060 | self-heating compensation in 0.01 °C (see below) |
| `CO2_LED_GOOD_MAX_PPM` / `CO2_LED_WARN_MAX_PPM` | 1000 / 1400 | green / yellow / red thresholds |
| `CO2_LED_INTERVAL_S`, `CO2_LED_BLIP_MS`, `CO2_LED_BRIGHTNESS` | 30, 100, 40 | LED blink |
| `CO2_RESET_HOLD_S` | 5 | BOOT hold time for leaving the network |
| `CO2_ZB_PRIMARY_CHANNEL_MASK` | all | Zigbee channels |
| `CO2_LED_TEST`, `CO2_ZB_SCAN_DIAG`, `CO2_USJ_DIAG`, `CO2_DIAG_NO_ZIGBEE` | off | diagnostics (LED test, beacon scan when pairing fails, raw USB test, run without Zigbee) |

## Calibration and accuracy

- **Temperature offset:** the ESP32-H2 warms the sensor. The firmware writes `CO2_TEMP_OFFSET_CENTI_C` to the SCD40 at every start, and the SCD40 then corrects both temperature and humidity. The default of 10.6 °C was measured on the open stack against a reference thermometer. In the closed case the sensor read about 1.7 °C high. Tune the value for your own setup once the sensor is in its final place.
- **CO2 self-calibration (ASC)** is left at the SCD40 factory default, which is on. ASC assumes the sensor sees fresh outdoor air (about 400 ppm) regularly, roughly once a week. In a room that is aired every now and then, that is fine.
- **Placement:** keep the sensor away from the ESP's heat. Don't put it in direct sun, and keep it out of the breath zone.

## Case

The case is in `hardware/case/`. It is a parametric FreeCAD script with ready-to-print STL and 3MF files.

- **Material and print:** white PETG, two parts, no supports.
- **LED:** the RGB LED shines through a 0.4 mm thin window in the front wall.
- **Ventilation:** slits at the bottom and top let air flow past the sensor by convection.
- **Mounting:** the back cover has two keyholes for small nails.

Details are in [hardware/case/README.md](hardware/case/README.md).

## 3D models

`hardware/CO2-Sensor_simplified.step` is a simplified stack model: boxes at the real positions of the boards and parts. `hardware/model/build_simplified_assembly.py` builds it. The case fits against it, and `hardware/case/check_fit.py` checks that.

The detailed vendor models are **not** included because they aren't mine:

- the ESP32-H2 SuperMini model is from GrabCAD;
- the SCD40 model is from Sensirion.

Download them there if you want a detailed render.

`hardware/SCD4x_module/` contains my KiCad reconstruction of the SCD40 breakout, plus photos of the real module. It references the Sensirion SCD40 3D model through the KiCad user model folder.

## Known limitations

- **Weak radio:** the SuperMini's small chip antenna is weak. At 4–5 m from the coordinator the link worked, but the signal was low. A Zigbee router nearby helps.
- **Serial log:** the USB log needs `usb_log.py` (see above).
- **No OTA:** firmware updates go over USB.

## Links

- [Sensirion SCD40 product page and datasheet](https://sensirion.com/products/catalog/SCD40)
- [ESP-IDF](https://github.com/espressif/esp-idf), [esp-zigbee-sdk](https://github.com/espressif/esp-zigbee-sdk)

## Feedback

This is my first project on GitHub, so feedback and suggestions are very welcome: just open an issue.

## License

[MIT](LICENSE)
