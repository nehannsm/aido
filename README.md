<div align="center">

# 🤖 AIDO — MedBot

### AI-Driven Healthcare Robotics
*whispering care, guiding health*

[![ESP32](https://img.shields.io/badge/platform-ESP32-000000?style=flat-square&logo=espressif)](https://www.espressif.com/)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg?style=flat-square)](#license)
[![Status](https://img.shields.io/badge/status-active%20development-brightgreen?style=flat-square)]()
[![Arduino](https://img.shields.io/badge/built%20with-Arduino-00979D?style=flat-square&logo=arduino)](https://www.arduino.cc/)
[![Award](https://img.shields.io/badge/🏆-KFED%20Venturist%20Winner-gold?style=flat-square)]()

**A self-contained autonomous robot that monitors vitals, dispenses medicine on schedule, and navigates a room — controlled entirely from a phone browser, no app or internet required.**

[Features](#features) • [Hardware](#hardware) • [Getting Started](#getting-started) • [API](#api-reference) • [Demo](#demo-media)

</div>

---

MedBot is the current hardware/firmware iteration of **AIDO**, a healthcare robotics venture that began in 2018 as a Grade 4 school project and has since grown into a validated concept with a full commercial and technical roadmap — a fully articulated financial model, three-tier product architecture, an AI/ML integration framework, a global supply chain strategy, and an ESG framework aligned with five UN Sustainable Development Goals.

This repository holds the working firmware: a WiFi-controlled robot combining manual/line-following driving, an automated medicine dispenser, a scheduling system, and real-time vital-sign monitoring — all served from a self-hosted web app straight off the ESP32 itself.

> 🏆 **First Place** — Venturist Entrepreneurship Summer Camp, Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy — certified by Stanford University & Digital Media Academy (Silicon Valley) — awarded by H.E. Alia Al Mazrouei, CEO of KFED
> 🥈 **1st Runner-Up** — Trusity Interschool STEAM Competition (STEM.org accredited), Feb 2023

---

## Table of Contents

1. [Project Background](#project-background)
2. [Features](#features)
3. [Hardware](#hardware)
4. [Firmware Architecture](#firmware-architecture)
5. [Getting Started](#getting-started)
6. [Using the Web App](#using-the-web-app)
7. [API Reference](#api-reference)
8. [Repository Structure](#repository-structure)
9. [Development Timeline](#development-timeline)
10. [Demo Media](#demo-media)
11. [Recognition & Validation](#recognition--validation)
12. [Roadmap](#roadmap)
13. [Author](#author)

---

## Project Background

AIDO addresses two converging pressures on modern healthcare systems: the demographic strain of aging populations, and the persistent gap in hygiene infrastructure and clinical labour capacity — a gap that is especially visible in high-growth markets like the UAE.

The proposed solution is an autonomous, AI-ready robotic entity that supplements (not replaces) human healthcare workers across four pillars:

- **Physiological monitoring** — oxygen saturation, heart rate, temperature
- **Hygiene and sanitation** — automated disinfection routines
- **Medicine transport and recognition** — autonomous delivery via line-following navigation
- **Personal care** — scheduled reminders, emergency alerting, rapid mobility

MedBot (this repo) is the technical implementation of that concept on an ESP32, replacing the original Makeblock mBot prototype with custom hardware and firmware.

## Features

- 🕹️ **Dual drive modes** — manual control (on-screen D-pad, touch, or arrow keys/WASD) and autonomous line-following
- 🚧 **Obstacle avoidance** — ultrasonic sensor with hysteresis to prevent stutter near the trip threshold
- 💊 **Automated medicine dispenser** — servo-driven, steps +15° per press, wraps after a full rotation
- ⏰ **Medication scheduling** — set recurring or one-off dose times by day/hour/minute; on-screen and OLED alerts when a dose is due
- ❤️ **Live vitals monitoring** — heart rate, SpO₂, and body temperature via a MAX30102 pulse oximeter, with finger-presence detection
- 📟 **OLED status display** — mode, action, distance, servo position, dispense/medicine alerts
- 🌐 **Self-hosted web app** — no external server or app; ESP32 broadcasts its own WiFi access point and serves the full control UI
- 🛡️ **Fail-safe watchdogs** — control commands time out if the browser tab is closed, backgrounded, or loses connection

## Hardware

| Component | Role | Notes |
|---|---|---|
| ESP32 dev board | Main controller | Runs firmware, hosts WiFi AP + web server |
| Cytron MDD10A | Dual motor driver | Sign-magnitude PWM + DIR mode |
| 2× DC motors | Drive | Left/right differential drive |
| HC-SR04 (or equivalent) | Ultrasonic ranging | Obstacle detection |
| 2× IR line sensors | Line following | Debounced digital inputs |
| SSD1306 (0.96", 128×64) | OLED display | I²C, shares bus with MAX30102 |
| Servo motor | Medicine dispenser | Attaches only during a move to avoid current draw/jitter |
| MAX30102 | Pulse oximeter | I²C, heart rate + SpO₂ + die temperature |

### Pin Mapping

| Signal | GPIO | Notes |
|---|---|---|
| Left motor PWM | 25 | Own LEDC channel/timer (0) |
| Left motor DIR | 33 | |
| Right motor PWM | 27 | Own LEDC channel/timer (1) |
| Right motor DIR | 26 | |
| Ultrasonic TRIG | 19 | |
| Ultrasonic ECHO | 18 | |
| IR sensor (left) | 4 | `INPUT_PULLUP` |
| IR sensor (right) | 5 | Strapping pin — move to 18 if boot issues occur |
| Servo (dispenser) | 23 | 50 Hz, 500–2400 µs pulse range |
| I²C SDA / SCL (OLED + MAX30102) | 21 / 22 | OLED @ 0x3C, MAX30102 @ 0x57 — coexist fine |

**Important:** Motor PWM is deliberately kept on its own LEDC timer (timer 0) so the servo library — which is handed timers 1–3 — can never collide with it. Mixing the two is what causes audible motor buzz/shake.

## Firmware Architecture

The firmware runs a **fully non-blocking main loop** — nothing in `loop()` uses `delay()`, so driving, sensing, the web server, vitals polling, and the OLED can all update independently on their own intervals:

| Task | Interval |
|---|---|
| Web server client handling | Every loop pass |
| Vitals FIFO drain (MAX30102) | Every loop pass (must stay frequent to avoid FIFO overflow) |
| Clock tick + schedule check | 1 s |
| Ultrasonic distance read | 60 ms (with 15 cm/20 cm on/off hysteresis) |
| IR line sensor read | 20 ms (two matching samples required to accept a new value) |
| OLED redraw | 200 ms |
| Die temperature read | 3 s (conversion takes ~30 ms) |

**Driving logic:**
- *Manual mode* — the browser holds a command (`F`/`B`/`L`/`R`/`S`) and sends a heartbeat every 200 ms. If three heartbeats are missed (~600 ms), the bot stops automatically — protecting against a closed tab, dropped WiFi, or backgrounded page.
- *Line-follower mode* — steering is driven directly by the two debounced IR sensors (`LOW` = black line, `HIGH` = white), and the web control pad is disabled/dimmed while this mode is active.
- In both modes, forward motion is blocked if an obstacle is detected within the trip distance.

**Medicine dispenser:** each `/dispense` call advances the servo 40° (wrapping at 180°), increments a dose counter, clears any pending medicine alert, and briefly attaches/detaches the servo to avoid holding current when idle.

**Vitals pipeline:** raw IR/Red samples are pulled from the MAX30102 FIFO continuously; a rolling 100-sample buffer (4 s @ 25 Hz) feeds the Maxim heart-rate/SpO₂ algorithm once per second. Readings are only trusted once a finger is detected (raw IR above threshold) *and* the algorithm reports the value as valid.

## Getting Started

### Required Libraries (Arduino Library Manager)

- `Adafruit GFX Library`
- `Adafruit SSD1306`
- `ESP32Servo`
- `SparkFun MAX3010x Pulse and Proximity Sensor Library`

### Flashing

1. Open `MedBot_ESP32_V1/MedBot_ESP32_V1.ino` in the Arduino IDE (or PlatformIO).
2. Select your ESP32 board and port.
3. Install the libraries listed above.
4. Wire the hardware per the [pin mapping](#pin-mapping) table.
5. Upload.

### Connecting

1. On any phone/laptop, join the WiFi network **`MedBot`** (password `12345678`).
2. Open a browser to **`http://192.168.4.1`**.
3. The control web app loads automatically — no app install required.

## Using the Web App

The app is a single mobile-friendly page with three tabs:

- **Control** — choose Manual or Line Follower mode; drive with the on-screen D-pad, touch, or arrow keys/WASD; dispense medicine; view live mode/action/distance/servo status.
- **Medicine** — dispense on demand, view total doses given, and schedule recurring or one-off doses by day and time. A banner appears (in-app and on the OLED) when a dose is due.
- **Vitals** — live heart rate, SpO₂, and temperature, with a pulse indicator and prompts if no finger is detected or the sensor is missing.

## API Reference

All endpoints are served by the ESP32's built-in web server on port 80.

| Endpoint | Method | Params | Description |
|---|---|---|---|
| `/` | GET | — | Serves the control web app |
| `/cmd` | GET | `c` (F/B/L/R/S) | Sets the current manual drive command |
| `/mode` | GET | `m` (0=manual, 1=line) | Switches drive mode |
| `/dispense` | GET | — | Advances the dispenser servo one step |
| `/settime` | GET | `d,h,m,s` | Syncs the onboard clock from the browser |
| `/add` | GET | `d,h,m` | Adds a scheduled dose (day/hour/minute) |
| `/del` | GET | `i` | Removes a scheduled dose by index |
| `/list` | GET | — | Returns scheduled doses as JSON |
| `/status` | GET | — | Returns mode, action, distance, servo angle, dose count, obstacle/alert flags, and vitals as JSON |

## Repository Structure

```
.
├── MedBot_ESP32_V1/
│   └── MedBot_ESP32_V1.ino     # Full firmware: WiFi AP, web server, motor/servo/sensor control, vitals
├── LICENSE
└── README.md
```

> Demo photos and videos are hosted externally on Google Drive (linked in [Demo Media](#demo-media)) rather than committed to the repo.

## Development Timeline

| Period | Milestone |
|---|---|
| 2018–19 (Grade 4) | Initial prototype on Makeblock mBot; first place in intraschool qualifiers |
| 2019–20 (Grade 5) | Entered MakeX Spark — Code for Health; project titled "AIDO the Auspice Frontier" |
| 2020–22 (Grades 6–7) | Sole ownership assumed; pivot from pure engineering to full venture development; market/demographic research begins |
| 2022–23 (Grades 7–8) | Major technical refinement: NLP mic array, GSM module, RTC, OLED display added; four functional pillars defined |
| Feb 2023 (Grade 8) | 1st Runner-Up, Trusity Interschool STEAM Competition — first external commercial validation |
| 2023–24 (Grades 9–10) | First Place, Venturist Entrepreneurship Summer Camp (KFED/ADGM); full financial model and ESG/SDG framework finalized |
| 2024–25 (Grade 11) | 10-year strategic roadmap finalized; website prototype and social media presence launched |
| 2025–26 (Grade 12) | Current ESP32 MedBot build; ongoing firmware refinement and documentation |

## Demo Media

Photo and video evidence of MedBot's functionality — line-following navigation, obstacle avoidance, medicine dispensing, and vitals monitoring — is hosted on Google Drive to keep this repository lightweight:

**📁 [View demo photos & videos →](https://drive.google.com/drive/folders/1iWQ7Qx2RGkOL-6Ibdv7PHzh-GGTKhvBa?usp=sharing)**

## Recognition & Validation

- **First Place** — Venturist Entrepreneurship Summer Camp, Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy; certified by Stanford University and Digital Media Academy (Silicon Valley); ISTE Standards Seal of Alignment. Awarded by H.E. Alia Al Mazrouei, CEO of KFED.
- **1st Runner-Up** — Most Innovative Project Award, Trusity Interschool STEAM Competition (STEM.org accredited), Feb 2023.
- **First Place** — Intraschool Global Qualifiers, The Indian High School Dubai, 2018–19.
- **MakeX Spark — Code for Health (2020–21)** — international robotics competition entry, assessed across Electronic Technology, Programming Ability, Design Ability, Innovation Thinking, and Communication Skills.

## Roadmap

- **Years 1–3:** Market launch, brand establishment, initial UAE hospital deployment partnerships
- **Years 4–7:** Mass production and per-institution customization
- **Years 8–10:** Global brand establishment, UAE as proof-of-concept for international expansion
- **Near-term technical goals:** deployment-ready prototype, expanded ML-based drug recognition, computer-vision hygiene compliance monitoring, adaptive learning from deployment data

## Author

**Nehan Naseem Ali** — The Indian High School Dubai
Project duration: 2018–present (7+ years)

[LinkedIn](https://www.linkedin.com/in/nehan-naseem-b860a3406/) • [nehan.nsm@gmail.com](mailto:nehan.nsm@gmail.com)

## License

This project is licensed under the [MIT License](LICENSE) — free to use, modify, and build on, with attribution.

## Contributing

This is currently a solo student venture, but suggestions, issues, and pull requests are welcome — particularly around the ML drug-recognition pipeline and computer-vision hygiene monitoring roadmap items. Open an issue before submitting a large PR.

---

<div align="center">

**If this project resonates with you, consider giving it a ⭐ — it helps more than you'd think.**

</div>
