<div align="center">

# NEMA 34 Bipolar Stepper — DM556 + Arduino UNO R4 WiFi

**Smooth, WiFi-controlled motion for a high-torque NEMA 34 stepper.**

Drive an ISL **MOT-I-81618** (NEMA 34, 3 A/phase) through a **DM556** microstep driver,
commanded from a phone or laptop over WiFi. Stepping runs on a hardware-timer interrupt
with a trapezoidal **acceleration/deceleration ramp** — quiet, smooth, and able to reach
high RPM without stalling.

![Board](https://img.shields.io/badge/Board-Arduino%20UNO%20R4%20WiFi-00979D?logo=arduino&logoColor=white)
![Driver](https://img.shields.io/badge/Driver-DM556-e8890c)
![Motor](https://img.shields.io/badge/Motor-NEMA%2034-6a1b9a)
![Language](https://img.shields.io/badge/C%2B%2B-Arduino-00599C?logo=cplusplus&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-3fb950)

<br>

<img src="motor.jpg" alt="ISL MOT-I-81618 NEMA 34 stepper motor" width="360">

</div>

---

## Overview

The web page gives **Run / Stop**, **angle moves**, **jog** buttons, a **speed slider**
and an **acceleration slider**, with a live position/RPM readout. Under the hood a 25 kHz
timer ISR generates STEP/DIR pulses through a phase accumulator, and a trapezoidal ramp
handles smooth starts, stops, and direction reversals.

<div align="center">
<img src="webui.png" alt="Web control interface: run/stop, angle move, jog, speed and acceleration sliders, live status" width="330">
</div>

## Hardware

<table>
<tr>
<td width="50%" valign="top">

**Motor — ISL MOT-I-81618**
- NEMA 34 hybrid bipolar, 4-wire
- 1.8° step (200 full steps/rev)
- 3 A/phase · 1.2 Ω · 7.1 mH
- Holding torque 35.5 kg·cm
- Front shaft Ø12 mm (flat), rear Ø9.5 mm

</td>
<td width="50%" valign="top">

**Driver — DM556**
- Bipolar H-bridge, microstepping
- 20–50 V DC · up to 5.6 A
- STEP / DIR / ENA opto inputs
- DIP-set current & microstep

</td>
</tr>
<tr>
<td align="center"><img src="motor.jpg" alt="NEMA 34 motor" width="330"></td>
<td align="center"><img src="driver.jpg" alt="DM556 driver with current and microstep tables" width="330"></td>
</tr>
</table>

You also need a **36–48 V DC supply** (≤ 50 V) for the driver's motor rail.

## Wiring

<div align="center">
<img src="DM556_wiring_diagram.png" alt="Wiring diagram: UNO R4 WiFi to DM556 to NEMA 34 motor" width="760">
</div>

```
Arduino UNO R4 WiFi        DM556           (5 V signals, common-cathode)
  D3 (STEP) ------------>  PUL+
  D4 (DIR)  ------------>  DIR+
  GND       ------------>  PUL-  and  DIR-
                           ENA+ / ENA-  left unconnected  => always enabled

DM556 -> MOTOR (colors per ISL datasheet)
  A+ -> RED     A- -> WHITE      (coil A)
  B+ -> YELLOW  B- -> GREEN      (coil B)

DM556 -> POWER
  +V -> +36..48 V     GND -> supply 0V
```

> **Note:** the DM556 is opto-isolated — do **not** tie the Arduino GND to the supply 0V.

## DM556 DIP switches (for this motor)

<table>
<tr><td valign="top">

| Switch | Set | Meaning |
|:------:|:---:|---------|
| SW1 | OFF | **~3.2 A** peak |
| SW2 | OFF | (near 3 A rating) |
| SW3 | ON  | |
| SW4 | OFF | half current at standstill |
| SW5 | ON  | **3200 pulses/rev** |
| SW6 | ON  | = 1/16 microstep |
| SW7 | OFF | (matches `STEPS_PER_REV`) |
| SW8 | ON  | |

Runs hot? drop to 2.7 A. Need more torque? up to 4.3 A.

</td>
<td align="center" valign="top"><img src="dip-switches.jpg" alt="DM556 DIP switches" width="380"></td>
</tr>
</table>

## Sketches

| File | Purpose |
|------|---------|
| [`DM556_NEMA_AutoTest.ino`](DM556_NEMA_AutoTest.ino) | Bring-up test — upload first. Motor spins 1 rev CW, then 1 rev CCW, looping. Confirms wiring / driver / DIP. |
| [`DM556_NEMA_WiFi.ino`](DM556_NEMA_WiFi.ino) | Full WiFi web control with the acceleration ramp. |

**Using the WiFi sketch**

1. Put your WiFi name/password in `WIFI_SSID` / `WIFI_PASS` (2.4 GHz network).
2. Upload, open **Serial Monitor @ 115200** — it prints the IP, e.g. `http://192.168.1.42/`.
3. Open that address in a browser on the same network.

Open each `.ino` on its own; the Arduino IDE will offer to move it into a matching folder (that's normal).

## How it works

- **Timer ISR @ 25 kHz** drives STEP/DIR; a **phase accumulator** emits evenly spaced pulses (smooth, no rate quantization).
- **Trapezoidal ramp** accelerates to target speed, cruises, and decelerates to land on finite moves; direction reversal brakes to zero first.
- The web UI is served from `/`; commands are simple GET requests, and `/status` polling is throttled and non-overlapping so the R4's WiFi stack doesn't back up.

## HTTP API

```
/cmd?a=runcw            /cmd?a=runccw           /cmd?a=stop
/cmd?a=cw&v=90          /cmd?a=ccw&v=180        /cmd?a=rev&v=2
/cmd?a=rpm&v=120        /cmd?a=acc&v=8000       /cmd?a=zero
/status   ->  {"pos":..,"deg":..,"rpm":..,"now":..,"mode":".."}
```

## Notes

- A NEMA 34 run **unloaded** is naturally noisy/growly — adding a load damps it.
- The datasheet's **3.6 V rated voltage** is just I×R (3 A × 1.2 Ω), **not** the supply. A chopper driver takes 36–48 V and limits the *current* — set the DIP current, not the voltage.

## License

Released under the [MIT License](LICENSE).
