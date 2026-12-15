"""Show the CO2 sensor's log over the ESP32-H2 USB-Serial/JTAG port.

On this board, the chip's sending direction over USB is dead after a power-on or RST-button
reset: the PC receives nothing, although the firmware runs and receives data. After a reset
triggered over USB (ROM reports "rst:0x15 (USB_UART_HPSYS)"), the USB connection stays up and
the log works, from the bootloader on. This script therefore first resets the chip over USB,
then follows the port and prints everything. A software restart (esp_restart, crash, BOOT press)
also re-enumerates USB and kills the sending direction again (tested 2026-11-23), so whenever the
port comes back, the script resets over USB once more. Output sent before the restart (e.g. a
panic backtrace) has already arrived by then.

Reset sequence (found empirically on 2026-11-23): open the port with DTR=1 RTS=1, close it, and
reopen it with DTR=1 RTS=0. This boots the app normally (boot:0x8 SPI_FAST_FLASH_BOOT), not the
download mode. The Zigbee pairing is not affected.

Usage (PowerShell, from firmware/):
    & "$env:USERPROFILE\\.platformio\\penv\\Scripts\\python.exe" tools\\usb_log.py COM5
    ... tools\\usb_log.py COM5 --no-reset      # only listen
    ... tools\\usb_log.py COM5 --seconds 120   # stop after 120 s (default: until Ctrl+C)
"""
import argparse
import sys
import time

import serial
from serial.tools import list_ports


def open_port(port, dtr, rts):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.1
    s.dtr, s.rts = dtr, rts
    s.open()
    return s


def usb_reset(port):
    s = open_port(port, True, True)
    time.sleep(0.3)
    s.close()
    return open_port(port, True, False)


def present(port):
    return any(p.device == port for p in list_ports.comports())


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("port", help="COM port, e.g. COM5")
    ap.add_argument("--no-reset", action="store_true", help="do not reset over USB first")
    ap.add_argument("--seconds", type=float, default=0, help="stop after N seconds (0 = until Ctrl+C)")
    a = ap.parse_args()

    t0 = time.time()
    s = open_port(a.port, True, False) if a.no_reset else usb_reset(a.port)
    if not a.no_reset:
        print(f"[usb_log] reset {a.port} over USB", file=sys.stderr)
    try:
        while not a.seconds or time.time() - t0 < a.seconds:
            if s is None:
                time.sleep(0.2)
                if present(a.port):
                    try:
                        if a.no_reset:
                            s = open_port(a.port, True, False)
                            print(f"\n[usb_log] {a.port} back (no USB reset: the log may stay silent)",
                                  file=sys.stderr)
                        else:
                            # After any restart that re-enumerates USB (RST, esp_restart, crash), the
                            # sending direction is dead again, so reset over USB once more.
                            time.sleep(0.5)
                            s = usb_reset(a.port)
                            print(f"\n[usb_log] {a.port} back, reset over USB again", file=sys.stderr)
                    except serial.SerialException:
                        s = None
                continue
            try:
                data = s.read(4096)
            except serial.SerialException:
                print(f"\n[usb_log] {a.port} gone (restart/reset)", file=sys.stderr)
                try:
                    s.close()
                except Exception:
                    pass
                s = None
                continue
            if data:
                sys.stdout.write(data.decode("utf-8", "replace"))
                sys.stdout.flush()
    except KeyboardInterrupt:
        pass
    finally:
        if s is not None:
            s.close()


if __name__ == "__main__":
    main()
