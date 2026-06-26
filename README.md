# QNimble Quarto — `IntervalTimer` `end()`/`begin()` churn freezes the board

A minimal, self-contained reproduction of a hard board lock-up in the stock Teensy-core
`IntervalTimer` on the qNimble Quarto, together with a one-line fix. Flash one file, run one
Python script, watch the board wedge; flip a `#define`, re-flash, watch it survive.

## TL;DR

* Repeatedly calling `IntervalTimer::end()` / `begin()` on a running timer can leave a **fired PIT
  channel's interrupt flag (`TFLG`) set on a channel whose callback was just removed**.
* The four PIT channels share **one** interrupt vector. The core's handler clears `TFLG` only for
  channels that *still* have a callback, so that stray flag is never cleared and the shared PIT
  interrupt **re-fires forever** — an interrupt storm that starves everything else, USB included.
  The board wedges; only a re-flash or power-cycle brings it back.
* Measured on a Quarto (core `qnimble:imxrt 2.5.2`): the board **froze within the first ~11,000
  end/begin cycles on every run** (10,600–10,750 across repeated trials).
* The fix: **clear `TFLG` whenever a channel has fired, regardless of the callback.** The same
  torture test then **survived 500,000 cycles with zero freezes**.

## What's in here

```
firmware/
  firmware.ino     the reproduction sketch; one  #define USE_FIX  flips buggy <-> fixed
  PitTimer.h       the fix: a drop-in copy of IntervalTimer ...
  PitTimer.cpp     ... with the one-line handler change (documented at the top of the file)
reproduce.py       host script: starts the churn and reports FROZE or SURVIVED
README.md          this file
```

The whole reproduction is one loop:

```cpp
for (uint32_t n = 1; n <= TARGET; n++) {
    timer.end();
    timer.begin(onTimer, PERIOD);   // churn a live timer: end then begin
}
```

(This is exactly the `end()`/`begin()` churn that wedged our application, where it ran on the live
50 kHz laser-sweep timer. Standalone there is no other timer keeping it firing, so `PERIOD` is set
to 1 µs — short enough that the lone timer fires between `end()` and `begin()`. In a real
application a single unlucky `begin()`/`end()` on a running timer is enough.)

## Reproduce it

Requirements: `arduino-cli` with the `qnimble:imxrt` core installed, Python with `pyserial`
(`pip install pyserial`). Replace `<PORT>` with your board's port (e.g. `COM4`,
`/dev/ttyACM0`); `reproduce.py` auto-detects it if you omit the argument.

**1 — Flash the buggy build (default, `USE_FIX 0`) and run the host script:**

```
arduino-cli compile --upload --port <PORT> --fqbn qnimble:imxrt:quarto firmware
python reproduce.py <PORT>
```

The board churns for a moment, then goes silent — it is wedged:

```
[board] READY mode=BUGGY  (stock IntervalTimer)
[board] survived    10,500 begin/end cycles

[host] the board went SILENT after ~10,700 begin/end cycles.
[host] the chip is wedged by the shared-PIT interrupt storm (USB is dead).
[host] RESULT: BUG REPRODUCED.  Re-flash (or power-cycle) to recover.
```

**2 — Set `USE_FIX 1` in `firmware/firmware.ino`, re-flash, and run it again.**
(Re-flashing also recovers the wedged board — no replug needed.)

```
arduino-cli compile --clean --upload --port <PORT> --fqbn qnimble:imxrt:quarto firmware
python reproduce.py <PORT>
```

The same churn now runs to completion:

```
[board] survived   500,000 begin/end cycles
[host] RESULT: no freeze -- the PitTimer fix holds.  PASS
```

## Root cause

The four PIT channels share a single interrupt vector (`IRQ_PIT`). The core handler
(`cores/imxrt/IntervalTimer.cpp`) walks the channels and only touches a channel that *still* has a
callback registered:

```c
// stock core handler: TFLG is cleared ONLY when a callback is present
if (funct_table[i] != nullptr && channel->TFLG) {
    channel->TFLG = 1;          // clear the flag
    funct_table[i]();           // run the callback
}
```

`IntervalTimer::end()` removes the callback **before** it disables the channel:

```c
void IntervalTimer::end() {
    ...
    funct_table[index] = nullptr;   // (1) callback removed
    channel->TCTRL = 0;             // (2) channel disabled
    channel->TFLG  = 1;             // (3) flag cleared
    ...
}
```

If the timer rolls over in the tiny window between (1) and (2) — callback already `nullptr`,
channel still enabled — `TFLG` gets set, the shared handler runs, sees `funct_table[i] == nullptr`,
and **skips clearing `TFLG`**. The channel is still enabled, so the flag immediately re-asserts the
interrupt; the handler re-enters; `end()` never reaches step (2). The result is an unbreakable
interrupt storm: the CPU spins in the handler forever and nothing else — including the USB stack —
runs again.

## The fix (one line of behaviour)

Clear `TFLG` whenever a channel has fired, **independent of whether a callback is attached** — see
`firmware/PitTimer.cpp`:

```c
// fixed handler: clear the flag first, then call the callback only if there is one
if (channel->TFLG) {
    channel->TFLG = 1;
    if (funct_table[i]) funct_table[i]();
}
```

A stray flag on a callback-less channel is now always cleared, so the interrupt cannot storm.
`PitTimer` is otherwise a byte-for-byte copy of the core `IntervalTimer` (same API, drop-in
replacement); the handler above is the only change.

## Suggested upstream change

Apply the same guard in `cores/imxrt/IntervalTimer.cpp`'s handler: clear `TFLG` for any channel
whose flag is set, then dispatch the callback only when one is present. (Equivalently, clearing the
flag in `end()` *before* — not after — disabling the channel would also close the window.)

## Environment

* Board: qNimble Quarto (i.MX RT1062)
* Core: `qnimble:imxrt` 2.5.2
* Host: Python 3 + `pyserial`, validated on Windows (COM port) — the script is OS-agnostic.

## License

MIT.
