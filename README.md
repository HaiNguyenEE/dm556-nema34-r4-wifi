# NEMA 34 Bipolar Stepper — DM556 + Arduino UNO R4 WiFi

WiFi web control for a **NEMA 34 bipolar stepper** (ISL MOT-I-81618) driven by a
**DM556** microstep driver, using an **Arduino UNO R4 WiFi**. Stepping runs on a
hardware timer interrupt with a **trapezoidal acceleration/deceleration ramp**, so
motion is smooth and can reach high RPM without stalling. A phone-friendly web page
gives run/stop, angle moves, jog, a speed slider and an acceleration slider.

## Hardware

| Part | Notes |
|------|-------|
| Arduino UNO R4 WiFi | onboard ESP32-S3 for WiFi |
| ISL MOT-I-81618 | NEMA 34 hybrid bipolar, 1.8°, 3 A/phase, 1.2 Ω, 7.1 mH |
| DM556 | bipolar / microstep driver (20–50 V, up to 5.6 A) |
| DC supply | 36–48 V (≤ 50 V) for the driver's motor rail |

## Wiring

```
Arduino UNO R4 WiFi        DM556           (5V signals, common-cathode)
  D3 (STEP) ------------>  PUL+
  D4 (DIR)  ------------>  DIR+
  GND       ------------>  PUL-  and  DIR-
                           ENA+ / ENA-  left unconnected  => always enabled

DM556 -> MOTOR (colors per ISL datasheet)
  A+ -> RED     A- -> WHITE      (coil A)
  B+ -> YELLOW  B- -> GREEN      (coil B)

DM556 -> POWER
  +V -> +36..48V     GND -> supply 0V
  (DM556 is opto-isolated: do NOT tie Arduino GND to the supply 0V)
```

See `DM556_wiring_diagram.png` for the full diagram.

## DM556 DIP switches (for this motor)

- **Current** ~3.2 A: `SW1 off, SW2 off, SW3 on` (drop to 2.7 A if it runs hot; up to 4.3 A for more torque).
- `SW4 off` — half current at standstill (less heat).
- **Microstep 3200 pulses/rev = 1/16**: `SW5 on, SW6 on, SW7 off, SW8 on` — matches `STEPS_PER_REV` in the code.

## Sketches

- **`DM556_NEMA_AutoTest.ino`** — bring-up test. Upload it first; the motor spins one
  rev CW then one rev CCW on a loop. Confirms wiring/driver/DIP before anything else.
- **`DM556_NEMA_WiFi.ino`** — full WiFi web control with acceleration ramp.

### Using the WiFi sketch

1. Put your WiFi name/password in `WIFI_SSID` / `WIFI_PASS` (2.4 GHz network).
2. Upload, open Serial Monitor @ 115200 — it prints the IP, e.g. `http://192.168.1.42/`.
3. Open that address in a browser on the same network.

Open each `.ino` on its own; the Arduino IDE will offer to move it into a matching
folder (that's normal).

## How it works

- **Timer ISR** at 25 kHz drives STEP/DIR; a **phase accumulator** emits evenly spaced
  pulses (smooth, no rate quantization).
- **Trapezoidal ramp**: speed accelerates to the target, cruises, and decelerates to
  land on finite moves; direction reversal brakes to zero first.
- Web UI is served from `/`; commands are simple GET requests, and status is polled
  from `/status` (throttled + non-overlapping so the R4's WiFi stack doesn't back up).

## HTTP API

```
/cmd?a=runcw            /cmd?a=runccw           /cmd?a=stop
/cmd?a=cw&v=90          /cmd?a=ccw&v=180        /cmd?a=rev&v=2
/cmd?a=rpm&v=120        /cmd?a=acc&v=8000       /cmd?a=zero
/status   -> {"pos":..,"deg":..,"rpm":..,"now":..,"mode":".."}
```

## Notes

- A NEMA 34 run **unloaded** is noisy/growly by nature; adding a load damps it.
- `3.6 V rated voltage` on the datasheet is I×R (3 A × 1.2 Ω), **not** the supply — a
  chopper driver takes 36–48 V and limits current. Set the DIP current, not the voltage.

## License

MIT
