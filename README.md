# ESP32 Fail-Safe Thermal Hysteresis Interlock

A simulated embedded thermal safety controller built on the **ESP32** in **Wokwi**. It bridges predictive fault detection into deterministic hardware protection: continuously sampling an NTC temperature sensor, warning an operator ahead of thermal limits, and de-energizing a load relay if temperature exceeds a safe threshold or if the sensor fails.

- **Live Wokwi Simulation:** [Open in Wokwi](https://wokwi.com/projects/484677990814231553)
- **Firmware:** [`sketch.ino`](./sketch.ino)
- **Circuit Netlist:** [`diagram.json`](./diagram.json)

---

## System Overview

| Component | Pin / Interface | Role |
|---|---|---|
| ESP32 DevKit C v4 | 20 Hz control loop, 12-bit ADC | Samples thermistor, runs finite-state machine, drives relay & indicators |
| 10 kΩ NTC Thermistor (`Beta = 3950`) | `GPIO 34` (`ADC1_CH6`) | Analog thermal sensing (`0–4095` ADC counts converted via Beta equation) |
| Relay Module (NPN, Active-HIGH) | `GPIO 26` (`COM` -> `3V3`) | Fail-safe de-energize-to-trip load switch (`NO` = Load, `NC` = Fault) |
| Green LED (`LOAD ON`, 220 Ω) | Relay `NO` contact | Illuminated only when relay is actively energized |
| Amber LED (`WARN 50C`, 220 Ω) | `GPIO 25` | **Personal modification:** pre-trip advisory warning from `50.0 °C` to `59.9 °C` |
| Red LED (`TRIPPED`, 220 Ω) | Relay `NC` contact | Illuminated whenever relay drops out (overtemp, sensor fault, or MCU loss) |

---

## Safety & Control Logic

1. **Hysteresis Band (`60.0 °C` Trip / `45.0 °C` Reset)**
   - A single threshold causes rapid relay chatter when temperature oscillates near the limit, wearing contacts and stressing the load.
   - Once temperature reaches **`>= 60.0 °C`**, the controller transitions to `TRIPPED - OVERTEMP` and holds the load OFF until temperature cools all the way to **`<= 45.0 °C`** (`15.0 °C` deadband).
2. **Fail-Safe Architecture (De-Energize to Trip)**
   - The load is wired to the relay's **Normally Open (`NO`)** contact and only receives power while `GPIO 26` is driven `HIGH`.
   - If the ESP32 loses power, resets, crashes, or the control wire opens, the relay springs back to **Normally Closed (`NC`)**, disconnecting the load and lighting the red `TRIPPED` indicator automatically.
   - On boot, the relay initializes `LOW` (safe) and only energizes after a valid, in-range temperature reading is confirmed.
3. **Sensor Open/Short-Circuit Fault Detection**
   - Raw 12-bit ADC readings at the rails (`<= 10` or `>= 4085`) indicate a disconnected or shorted thermistor and immediately trigger `TRIPPED - SENSOR FAULT`.
4. **Personal Modification — Amber Pre-Warning Stage (`>= 50.0 °C`)**
   - Added a dedicated amber LED on `GPIO 25` to create a 3-stage traffic-light operator interface:
     - **`< 50.0 °C`:** Green ON (`RUN`)
     - **`50.0 °C – 59.9 °C`:** Green + Amber ON (`WARNING` — load still running, thermal rise flagged early)
     - **`>= 60.0 °C` (held until `<= 45.0 °C`):** Red ON (`TRIPPED` — load isolated, amber cleared)

---

## Verified Test Results & Measured Latency

![Verified Wokwi simulation of the ESP32 fail-safe thermal hysteresis interlock](assets/wokwi-verified.png)

All five states were verified in Wokwi across both hardware LEDs and the `115200` baud Serial Monitor:

| Test Case | Sensor Temp | Expected & Observed State | Green | Amber | Red | Measured Latency |
|---|---|---|---|---|---|---|
| 1. Cold Boot | `25.0 °C` | `RUN (LOAD ON)` | ON | OFF | OFF | Boot check |
| 2. Pre-Warning | `55.0 °C` | `WARNING (>= 50 C, LOAD ON)` | ON | ON | OFF | `137 µs` |
| 3. Overtemp Trip | `65.3 °C` | `TRIPPED - OVERTEMP` | OFF | OFF | ON | `137 µs` |
| 4. Hysteresis Hold | `50.0 °C` | Stayed `TRIPPED - OVERTEMP` | OFF | OFF | ON | Held (no chatter) |
| 5. Cool-Down Reset | `40.3 °C` | `RUN (LOAD ON)` | ON | OFF | OFF | `136 µs` |

Sample Serial Monitor capture:
```text
[BOOT] Temp 25.0 C -> State: RUN (LOAD ON)
>>> STATE CHANGE at t=17.16s | Temp: 55.0 C | New State: WARNING (>= 50 C, LOAD ON) | Reaction Latency: 137 us
>>> STATE CHANGE at t=21.36s | Temp: 65.3 C | New State: TRIPPED - OVERTEMP | Reaction Latency: 137 us
[t=34.1s] Temp: 50.0 C | State: TRIPPED - OVERTEMP
>>> STATE CHANGE at t=37.83s | Temp: 40.3 C | New State: RUN (LOAD ON) | Reaction Latency: 136 us
```

---

## Interview Learning Checklist

Use these prompts to walk through the design in technical interviews:

- [ ] **Why use hysteresis instead of one cutoff temperature?** Prevents rapid relay chatter around `60 °C` caused by sensor noise or thermal oscillation, protecting relay contacts and downstream motors.
- [ ] **What makes this interlock fail-safe?** De-energize-to-trip wiring (`NO` contact for load): losing MCU power, crashing firmware, or breaking the relay control wire automatically drops the load to OFF.
- [ ] **How does the ESP32 read the NTC thermistor?** The thermistor forms a voltage divider with a 10 kΩ series resistor into `GPIO 34` (12-bit ADC, `0–4095`). Firmware converts the ADC ratio to Kelvin using the Beta equation (`Beta = 3950`), then subtracts `273.15` for °C.
- [ ] **Why guard `raw <= 10 || raw >= 4085`?** Avoids divide-by-zero / `log(0)` math faults and catches physical open-circuit or short-circuit sensor failures by forcing `TRIPPED - SENSOR FAULT`.
- [ ] **Why add the 50 °C amber pre-warning LED?** Separates *advisory warning* from *hard shutdown*, giving an operator or upstream controller a `10 °C` margin to reduce load before a disruptive trip — and it stays OFF while tripped so the fault state is unambiguous.
- [ ] **What does `137 µs` reaction latency measure, and what is the real worst-case latency?** `137 µs` is the firmware path from ADC read to GPIO relay toggle. Because the loop runs at `20 Hz` (`delay(50)`), worst-case end-to-end detection latency is `~50 ms + 137 µs` (plus mechanical relay release time, typically `5–10 ms`). Moving to a hardware timer interrupt or comparator would tighten that further.
- [ ] **How would you harden this for real industrial hardware?** Add a hardware watchdog timer (WDT), flyback diode / optocoupler isolation on the relay coil, manual physical reset latch button for safety-critical loads, and ADC oversampling/filtering to reject EMI.
