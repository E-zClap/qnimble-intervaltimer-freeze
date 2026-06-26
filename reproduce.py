#!/usr/bin/env python3
"""
Reproduce (or disprove) the QNimble IntervalTimer interrupt-storm freeze.

    python reproduce.py [PORT]

Opens the board, starts the begin()/end() churn, and watches the heartbeats:

  * With the BUGGY firmware (USE_FIX 0) the heartbeats climb for a moment and then STOP
    dead -- the chip is wedged by the PIT interrupt storm and the USB link is gone.
  * With the FIXED firmware (USE_FIX 1) the heartbeats keep climbing to the end and the
    board reports DONE.

Only dependency: pyserial  (pip install pyserial)
"""

import sys
import time

import serial
from serial.tools import list_ports

QNIMBLE_VID = 0x1781          # qNimble Quarto USB vendor id
SILENCE_SEC = 3.0            # no heartbeat for this long while running => the board froze


def find_port():
    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == QNIMBLE_VID:
            return p.device
    if len(ports) == 1:
        return ports[0].device
    raise SystemExit("Could not pick a port automatically; pass one: python reproduce.py COM4\n"
                     "  available: " + ", ".join(p.device for p in ports))


def open_serial(port, attempts=30):
    """The board re-enumerates after a flash; retry until the port is openable."""
    last = None
    for _ in range(attempts):
        try:
            return serial.Serial(port, 115200, timeout=0.5)
        except Exception as exc:        # port not present yet / busy
            last = exc
            time.sleep(0.5)
    raise SystemExit(f"could not open {port}: {last}")


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else find_port()
    print(f"[host] using {port}")
    ser = open_serial(port)
    time.sleep(0.5)
    ser.reset_input_buffer()

    # wait for the firmware banner so we know which build is running
    mode = None
    t0 = time.monotonic()
    while time.monotonic() - t0 < 6.0:
        line = ser.readline().decode(errors="replace").strip()
        if line:
            print(f"[board] {line}")
        if line.startswith("READY"):
            mode = line
            break

    # start the churn
    ser.reset_input_buffer()
    ser.write(b"G")
    ser.flush()
    print("[host] sent start; watching the begin()/end() churn...\n")

    last_count = 0
    last_rx = time.monotonic()
    try:
        while True:
            line = ser.readline().decode(errors="replace").strip()
            now = time.monotonic()
            if line:
                last_rx = now
                nums = [t for t in line.split() if t.isdigit()]   # robust to coalesced lines
                if line.startswith("churned") and nums:
                    last_count = int(nums[-1])
                    print(f"\r[board] survived {last_count:>9,} begin/end cycles", end="", flush=True)
                elif line.startswith("DONE"):
                    total = int(nums[-1]) if nums else last_count
                    print(f"\r[board] survived {total:>9,} begin/end cycles")
                    print("\n[host] RESULT: no freeze -- the PitTimer fix holds.  PASS")
                    return 0
                elif not line.startswith("churned"):
                    print(f"\n[board] {line}")
            if now - last_rx > SILENCE_SEC:
                print(f"\n\n[host] the board went SILENT after ~{last_count:,} begin/end cycles.")
                print("[host] the chip is wedged by the shared-PIT interrupt storm (USB is dead).")
                print("[host] RESULT: BUG REPRODUCED.  Re-flash (or power-cycle) to recover.")
                return 0
    except serial.SerialException:
        print(f"\n\n[host] the serial link dropped after ~{last_count:,} begin/end cycles.")
        print("[host] the chip is wedged by the shared-PIT interrupt storm (USB is dead).")
        print("[host] RESULT: BUG REPRODUCED.  Re-flash (or power-cycle) to recover.")
        return 0
    finally:
        try:
            ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())
