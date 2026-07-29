<div align="center">

<h1>AIDO</h1>
<h3>Autonomous Healthcare Robotics</h3>
<p><em>whispering care, guiding health</em></p>

<p>
  <img src="https://img.shields.io/badge/platform-ESP32-black?style=for-the-badge&logo=espressif&logoColor=white" alt="ESP32">
  <img src="https://img.shields.io/badge/built%20with-C%2B%2B-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++">
  <img src="https://img.shields.io/badge/license-MIT-blue?style=for-the-badge" alt="MIT License">
  <img src="https://img.shields.io/badge/status-active-brightgreen?style=for-the-badge" alt="Active">
</p>

<p><b>An ESP32-powered healthcare robot that monitors vitals, dispenses medicine on schedule, and navigates autonomously — controlled entirely from a phone browser, with no app or internet connection required.</b></p>

<p>
  <a href="#overview">Overview</a> ·
  <a href="#features">Features</a> ·
  <a href="#hardware">Hardware</a> ·
  <a href="#getting-started">Getting Started</a> ·
  <a href="#api-reference">API</a> ·
  <a href="#demo">Demo</a>
</p>

</div>

<br>

## Overview

AIDO began in 2018 as a Grade 4 school project, built on curiosity about a simple question: why do healthcare systems still rely so heavily on human labour for tasks that are physically demanding, hygiene-critical, and repetitive? Seven years later, it's a validated venture with an award-winning pitch, a full financial model, and a working robot.

**MedBot** — this repository — is that robot's current firmware: an ESP32-based platform that drives, monitors patient vitals, dispenses medicine on a schedule, and serves its own control interface over WiFi, with nothing to install and no internet dependency.

<table>
<tr><td width="50%" valign="top">

**🏆 First Place**
Venturist Entrepreneurship Summer Camp — Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy. Certified by Stanford University & Digital Media Academy (Silicon Valley). Awarded by H.E. Alia Al Mazrouei, CEO of KFED.

</td><td width="50%" valign="top">

**🥈 1st Runner-Up**
Trusity Interschool STEAM Competition (STEM.org accredited), February 2023 — first external commercial validation of AIDO's MVP and financial model.

</td></tr>
</table>

## Features

| | |
|---|---|
| **Dual drive modes** | Manual (on-screen D-pad, touch, or arrow keys/WASD) and autonomous line-following, switchable live |
| **Obstacle avoidance** | Ultrasonic ranging with hysteresis — stops cleanly instead of stuttering near the trip threshold |
| **Automated dispensing** | Servo-driven medicine dispenser, one dose per press, tracked and counted |
| **Medication scheduling** | Recurring or one-off doses by day/time, with on-screen and OLED alerts when due |
| **Vitals monitoring** | Live heart rate, SpO₂, and body temperature via a MAX30102 pulse oximeter |
| **Onboard display** | SSD1306 OLED shows mode, action, distance, servo state, and medicine alerts in real time |
| **Self-hosted control** | ESP32 broadcasts its own WiFi network and serves the full UI — no app, server, or internet needed |
| **Fail-safe by design** | Drive commands auto-stop if the browser tab closes, backgrounds, or loses connection |

## Hardware

| Component | Role |
|---|---|
| ESP32 dev board | Main controller — runs the firmware, WiFi AP, and web server |
| Cytron MDD10A | Dual motor driver (sign-magnitude PWM + DIR) |
| 2× DC motors | Left/right differential drive |
| HC-SR04 (or equivalent) | Ultrasonic obstacle detection |
| 2× IR line sensors | Autonomous line-following |
| SSD1306, 0.96″ 128×64 | OLED status display (I²C) |
| Servo motor | Medicine dispenser actuator |
| MAX30102 | Pulse oximeter — heart rate, SpO₂, temperature (I²C) |

<details>
<summary><strong>Pin mapping</strong></summary>
<br>

| Signal | GPIO | Notes |
|---|---|---|
| Left motor PWM | 25 | Own LEDC timer (0) |
| Left motor DIR | 33 | |
| Right motor PWM | 27 | Own LEDC timer (0, ch. 1) |
| Right motor DIR | 26 | |
| Ultrasonic TRIG | 19 | |
| Ultrasonic ECHO | 18 | |
| IR sensor (left) | 4 | `INPUT_PULLUP` |
| IR sensor (right) | 5 | Strapping pin — move to 18 if boot issues occur |
| Servo (dispenser) | 23 | 50 Hz, 500–2400 µs pulse range |
| I²C SDA / SCL | 21 / 22 | Shared bus — OLED @ 0x3C, MAX30102 @ 0x57 |

Motor PWM is kept on its own LEDC timer so the servo library — which owns timers 1–3 — can never collide with it. Mixing the two is what causes audible motor buzz.

</details>

## Firmware Architecture

The main loop is **fully non-blocking** — no `delay()` calls — so driving, sensing, the web server, vitals polling, and the OLED all update independently:

| Task | Interval |
|---|---|
| Web server + vitals FIFO drain | Every loop pass |
| Clock tick + schedule check | 1 s |
| Ultrasonic read (15/20 cm hysteresis) | 60 ms |
| IR line sensor read (debounced) | 20 ms |
| OLED redraw | 200 ms |
| Die temperature read | 3 s |

<details>
<summary><strong>How driving, dispensing, and vitals work</strong></summary>
<br>

**Manual mode** — the browser holds a command (`F`/`B`/`L`/`R`/`S`) and sends a heartbeat every 200 ms. Three missed heartbeats (~600 ms) auto-stops the bot — protecting against a closed tab, dropped WiFi, or backgrounded page.

**Line-follower mode** — steering comes directly from the two debounced IR sensors; the manual control pad disables itself while this mode is active. In both modes, forward motion is blocked if an obstacle is within range.

**Dispensing** — each request advances the servo 40° (wrapping at 180°), increments a dose counter, and clears any pending medicine alert. The servo only stays attached during the move itself, to avoid holding current when idle.

**Vitals** — raw samples stream continuously from the MAX30102 FIFO into a rolling 100-sample buffer (4 s @ 25 Hz), feeding the Maxim heart-rate/SpO₂ algorithm once per second. Readings are only surfaced once a finger is detected *and* the algorithm reports them as valid.

</details>

## Getting Started

**Libraries** (Arduino Library Manager): `Adafruit GFX Library` · `Adafruit SSD1306` · `ESP32Servo` · `SparkFun MAX3010x Pulse and Proximity Sensor Library`

```
1. Open aido/aido.ino in the Arduino IDE (or PlatformIO)
2. Select your ESP32 board and port
3. Install the libraries above
4. Wire the hardware per the pin mapping table
5. Upload
```

**Connect:**

```
1. Join WiFi network "MedBot"  (password: 12345678)
2. Open a browser to http://192.168.4.1
```

The control app loads immediately — no install required.

## Using the App

| Tab | What it does |
|---|---|
| **Control** | Switch drive mode, drive with the D-pad/keyboard, dispense on demand, view live status |
| **Medicine** | Dispense, view dose count, schedule recurring or one-off doses by day/time |
| **Vitals** | Live heart rate, SpO₂, and temperature with finger-detection prompts |

## API Reference

All endpoints are served on port 80 by the ESP32's built-in web server.

| Endpoint | Params | Description |
|---|---|---|
| `/` | — | Serves the control web app |
| `/cmd` | `c` (F/B/L/R/S) | Sets the current manual drive command |
| `/mode` | `m` (0=manual, 1=line) | Switches drive mode |
| `/dispense` | — | Advances the dispenser one step |
| `/settime` | `d,h,m,s` | Syncs the onboard clock from the browser |
| `/add` | `d,h,m` | Adds a scheduled dose |
| `/del` | `i` | Removes a scheduled dose by index |
| `/list` | — | Returns scheduled doses (JSON) |
| `/status` | — | Returns mode, action, distance, servo, dose count, and vitals (JSON) |

## Demo

Photos and videos of MedBot in action — line-following, obstacle avoidance, dispensing, and live vitals — are hosted on Google Drive to keep this repo lightweight:

<p><a href="https://drive.google.com/drive/folders/1iWQ7Qx2RGkOL-6Ibdv7PHzh-GGTKhvBa?usp=sharing"><strong>→ View demo photos & videos</strong></a></p>

## Repository Structure

```
.
├── aido/
│   └── aido.ino     # Full firmware — WiFi AP, web server, motor/servo/sensor control, vitals
├── LICENSE
└── README.md
```

<details>
<summary><strong>Development timeline</strong></summary>
<br>

| Period | Milestone |
|---|---|
| 2018–19 (Grade 4) | Initial prototype on Makeblock mBot; first place, intraschool qualifiers |
| 2019–20 (Grade 5) | Entered MakeX Spark — Code for Health; titled "AIDO the Auspice Frontier" |
| 2020–22 (Grades 6–7) | Sole ownership assumed; pivot to full venture development; market research begins |
| 2022–23 (Grades 7–8) | NLP mic array, GSM module, RTC, and OLED added; four functional pillars defined |
| Feb 2023 (Grade 8) | 1st Runner-Up, Trusity Interschool STEAM Competition |
| 2023–24 (Grades 9–10) | First Place, Venturist Entrepreneurship Summer Camp (KFED/ADGM); full financial model finalized |
| 2024–25 (Grade 11) | 10-year roadmap finalized; website prototype and social presence launched |
| 2025–26 (Grade 12) | Current ESP32 MedBot build; ongoing firmware refinement |

</details>

<details>
<summary><strong>Full recognition & validation history</strong></summary>
<br>

- **First Place** — Venturist Entrepreneurship Summer Camp, Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy; certified by Stanford University and Digital Media Academy (Silicon Valley); ISTE Standards Seal of Alignment. Awarded by H.E. Alia Al Mazrouei, CEO of KFED.
- **1st Runner-Up** — Most Innovative Project Award, Trusity Interschool STEAM Competition (STEM.org accredited), Feb 2023.
- **First Place** — Intraschool Global Qualifiers, The Indian High School Dubai, 2018–19.
- **MakeX Spark — Code for Health (2020–21)** — international robotics competition entry, assessed across Electronic Technology, Programming Ability, Design Ability, Innovation Thinking, and Communication Skills.

</details>

## Roadmap

- **Years 1–3** — Market launch, brand establishment, initial UAE hospital deployment partnerships
- **Years 4–7** — Mass production and per-institution customization
- **Years 8–10** — Global brand establishment, UAE as proof-of-concept for international expansion
- **Near-term** — Deployment-ready prototype, ML-based drug recognition, computer-vision hygiene monitoring

## Author

**Nehan Naseem Ali** · The Indian High School Dubai
Project duration: 2018–present (7+ years)

[LinkedIn](https://www.linkedin.com/in/nehan-naseem-b860a3406/) · [nehan.nsm@gmail.com](mailto:nehan.nsm@gmail.com)

## License

Licensed under the [MIT License](LICENSE) — free to use, modify, and build on, with attribution.

---

<div align="center">
<sub>If this project resonates with you, consider leaving a ⭐ — it helps more than you'd think.</sub>
</div>
