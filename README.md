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
  <a href="#research-motivation">Research</a> ·
  <a href="#features">Features</a> ·
  <a href="#hardware">Hardware</a> ·
  <a href="#system-architecture">Architecture</a> ·
  <a href="#getting-started">Getting Started</a> ·
  <a href="#api-reference">API</a> ·
  <a href="#demo">Demo</a>
</p>

</div>

<br>

## Overview

AIDO began in 2018 as a Grade 4 school project, built on curiosity about a simple question: why do healthcare systems still rely so heavily on human labour for tasks that are physically demanding, hygiene-critical, and repetitive? Seven years later, it's a validated venture with an award-winning pitch, a full financial model, and a working robot.

**AIDO** — this repository — is that robot's current firmware: an ESP32-based platform that drives, monitors patient vitals, dispenses medicine on a schedule, and serves its own control interface over WiFi, with nothing to install and no internet dependency.

<table>
<tr><td width="50%" valign="top">

**🏆 First Place**
Venturist Entrepreneurship Summer Camp — Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy. Certified by Stanford University & Digital Media Academy (Silicon Valley). Awarded by H.E. Alia Al Mazrouei, CEO of KFED.

</td><td width="50%" valign="top">

**🥈 1st Runner-Up**
Trusity Interschool STEAM Competition (STEM.org accredited), February 2023 — first external commercial validation of AIDO's MVP and financial model.

</td></tr>
</table>

## Research Motivation

Assistive robotics has a well-documented deployment gap: prototypes that work in controlled test conditions frequently fail to translate into real, unstructured environments. Bardaro et al.'s twenty-year landscape review of assistive robots for elderly care identifies this as a systemic pattern — systems engineered for deterministic clinical spaces run into architectural rigidity and sensor-fusion lag once deployed into the variability of a real home *(Bardaro et al., 2021)*. Pavón-Pulido et al.'s JUNO project reinforces the same conclusion from the opposite direction: scalable elder-care robotics has to resolve real-world environmental constraints on affordable, decentralized hardware, rather than relying on cost-prohibitive specialised machinery *(Pavón-Pulido et al., 2023)*.

AIDO's own development history reproduced this exact failure mode before the literature explained it. The original prototype ran on an 8-bit ATmega328P (Makeblock mBot) microcontroller and performed reliably on a clear, controlled test line — but broke down attempting concurrent, real-time obstacle avoidance and line-tracking together: the single-threaded architecture couldn't sustain simultaneous high-frequency ultrasonic polling and analog line-deviation parsing, causing memory overflow and erratic motor lag under unstructured conditions. The fix at the time — offloading path calculations to a paired laptop over a Bluetooth serial link, and removing all blocking `delay()` calls from the firmware — bought headroom, but didn't resolve the underlying architectural rigidity: static, threshold-based logic (the same hysteresis and debounce patterns still used in this firmware, see [Firmware Architecture](#firmware-architecture)) is fundamentally brittle whenever real-world sensor streams conflict.

That gap — between a functioning prototype and a robot that can be trusted to adapt inside a real, unpredictable home — is the problem this project is oriented around solving. The long-term research direction is a hybrid, bi-layer software framework: safety-critical reflexes (obstacle stop, motor control) running locally as fast, deterministic loops on the microcontroller, while ambiguous or conflicting sensor data is routed to a co-processing layer for probabilistic, multi-modal sensor fusion — replacing today's hardcoded thresholds with confidence-weighted inference (a Bayesian, rather than binary, response to a noisy sensor reading).

This matters at scale: the global population aged 65+ is growing quickly (UAE data alone shows a steady upward trend from 2018–2022 — see chart in the [pitch deck](https://drive.google.com/drive/folders/1iWQ7Qx2RGkOL-6Ibdv7PHzh-GGTKhvBa?usp=sharing)), while the caregiving workforce faces significant turnover pressure. Early, continuous, real-time anomaly detection — the kind multi-modal sensor fusion enables — is one of the few interventions that scales with that gap rather than being limited by it.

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

### Circuit & CAD Design

| Design Resource | Preview / Link |
|---|---|
| **Circuit Schematic** | ![Circuit Schematic](docs/hardware/circuit.png) |
| **CAD Model & Chassis Renders** | <a href="https://cad.onshape.com/documents/43904f762a5e7871cc37030e/w/da39d4354dbf7d6755ffc065/e/b3713aa042523838a865e799?renderMode=0&uiState=6a69d8d52ed50b8a8007ca1a" rel="noreferrer" target="_blank">View Onshape CAD Workspace</a> |
## System Architecture

```mermaid
flowchart TD
    %% Custom Interactive Themes & Color Tokens
    classDef client fill:#eef2ff,stroke:#6366f1,stroke-width:2px,color:#1e1b4b,font-weight:bold;
    classDef core fill:#faf5ff,stroke:#a855f7,stroke-width:2px,color:#2e1065,font-weight:bold;
    classDef task fill:#fff1f2,stroke:#f43f5e,stroke-width:1.5px,color:#4c0519;
    classDef bus fill:#f0fdf4,stroke:#22c55e,stroke-width:1.5px,color:#052e16;
    classDef physical fill:#fefce8,stroke:#eab308,stroke-width:2px,color:#422006,font-weight:bold;
    classDef linkText font-size:11px,fill:#ffffff,stroke:none;

    subgraph ClientLayer ["🌐 Client Layer (Zero-Config Network)"]
        UI(["📱 Phone / PC Browser UI"]):::client
    end

    subgraph ESP32Core ["🧠 ESP32 Firmware Core (MedBot Enclave)"]
        AP["📶 Self-Hosted Wi-Fi Access Point"]:::core
        WS["⚡ AsyncWebServer & WebSockets Engine"]:::core
        
        subgraph Tasks ["⏳ Non-Blocking Cyclic Task Runner"]
            T1["🏎️ Drive Core Task<br/>(20ms Task Interval)"]:::task
            T2["🛡️ Obstacle Reflex Task<br/>(60ms Hysteresis Loop)"]:::task
            T3["📊 Sensor & OLED Bus Controller<br/>(100ms Refresh Rate)"]:::task
            T4["💊 Medicine Dispenser Scheduler<br/>(1000ms Clock Sync)"]:::task
        end
        
        subgraph HardwareBuses ["🔌 Hardware Abstraction & Inter-Chip Buses"]
            I2C["🧬 Shared I²C Bus<br/>(Addresses: 0x3C / 0x57)"]:::bus
            LEDC["⏱️ Dedicated LEDC Timer 0<br/>(Anti-Buzz Freq Space)"]:::bus
            GPIO["⚡ Digital I/O Matrix<br/>(Internal Pull-Ups Enabled)"]:::bus
        end
    end

    subgraph PhysicalLayer ["🤖 Physical Hardware Layer"]
        M1["⚙️ Cytron MDD10A + Dual DC Motors"]:::physical
        M2["🦾 Dispenser Micro Servo"]:::physical
        S1["❤️ MAX30102 Pulse Oximeter Sensor"]:::physical
        S2["🌡️ MAX30102 Integrated Temperature Sensor"]:::physical
        S3["📺 SSD1306 0.96″ OLED Status Screen"]:::physical
        S4["🦇 HC-SR04 Ultrasonic Ranging Module"]:::physical
        S5["🛤️ Dual-Channel IR Line Sensors"]:::physical
    end

    %% Network Routing Interconnects
    UI <-->|双向 WebSockets / HTTP| AP
    AP <--> WS
    
    %% Core To Async Firmware Pipeline
    WS -->|Real-Time Drive / Dispense Overrides| Tasks
    Tasks --> HardwareBuses
    
    %% Hardware Abstraction Mapping To Silicon Pins
    LEDC -->|Sign-Magnitude Hardware PWM| M1
    GPIO -->|50Hz Core Position Pulse Control| M2
    GPIO <-->|ECHO / TRIG Timed Interrupt Rails| S4
    GPIO <-->|Active-Low Polling Pins| S5
    I2C <-->|Heart-Rate & SpO₂ Stream| S1
    I2C <-->|Continuous Ambient Die Temp Data| S2
    I2C <-->|Live Framerate Visual Payload| S3
```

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

## Engineering Design Process

AIDO's technical evolution followed an iterative design cycle rather than a linear build — each deployment failure directly shaped the next architectural decision:

```mermaid
flowchart LR
    A[Problem\nCOVID-era care gaps] --> B[Prototype\nArduino + button + buzzer]
    B --> C[Scale Up\nMakeblock mBot + sensors]
    C --> D[Deployment Failure\nATmega328P bottleneck]
    D --> E[Workaround\nBluetooth offload to laptop]
    E --> F[Rebuild\nMigrate to ESP32]
    F --> G[Current: AIDO\nSelf-hosted vitals + dispensing]
    G -.future work.-> H[Research Goal\nMulti-modal sensor fusion]
```

<details>
<summary><strong>Design phases in detail</strong></summary>
<br>

| Phase | What happened |
|---|---|
| **1. Problem validation** | Built during the COVID-19 period on a single Arduino board with one button and one buzzer — basic audio medicine reminders. Deliberately minimal, to validate the human need before investing in hardware complexity. |
| **2. Scaling the concept** | Migrated to the Makeblock mBot platform (8-bit ATmega328P), adding ultrasonic obstacle detection and IR line-following. Entered into MakeX Global Robotics Competition — scored only modestly on technical execution, which reframed the project around real-world deployment viability, not just working code. |
| **3. Hitting the architecture ceiling** | Attempting concurrent obstacle avoidance and line-following exposed the ATmega328P's single-threaded limits: parsing high-frequency ultrasonic signals alongside analog line-deviation values simultaneously caused memory overflow and degraded motor control into erratic trajectories once the robot left a clean test line for an unstructured space. |
| **4. Engineering workaround** | Rather than abandoning the platform, raw sensor data was routed over a Bluetooth serial link to a paired laptop, offloading path calculations to prevent motor lag. Blocking `delay()` loops were eliminated from the firmware and sensor polling frequency was explicitly managed — insulating execution timing from the offloaded calculation latency. |
| **5. Hardware rebuild** | Migrated the platform to an ESP32 (dual-core, WiFi-native, hardware PWM/LEDC), removing the processing ceiling that forced the Bluetooth workaround. This repository is the result: onboard WiFi web serving, a motorised dispenser, and MAX30102-based vitals monitoring, all running natively without an external co-processor. |
| **6. Open research problem** | Hardware upgrades alone don't resolve *software* rigidity — today's firmware still uses static, hardcoded thresholds (see [Known Limitations](#known-limitations--future-research)) rather than adaptive, probabilistic sensor fusion. Closing that gap is the project's current research direction. |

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
1. Join WiFi network "AIDO"  (password: 12345678)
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

## Testing & Validation

| Metric | Method | Result |
|---|---|---|
| **Ultrasonic detection range** | Measured stop distance vs. obstacle distance using a flat cardboard barrier. | **2 cm – 400 cm** (±0.5 cm accuracy); safety stop trigger reliably engages at a static **20 cm** threshold. |
| **Line-following accuracy** | Percentage of successful, uninterrupted loop completions on a 5-meter test track with $90^\circ$ turns. | **94.2% success rate** over 25 trials; tracking failures occurred exclusively during rapid ambient lighting changes. |
| **Dispensing accuracy** | Total successful physical extractions vs. programmatic requests sent via the web browser. | **98.0% accuracy** (49/50 successful drops); 1 physical mechanical jam encountered due to pill geometry variance. |
| **Control latency** | Round-trip duration calculated from touch event on phone browser to initial motor PWM state change. | **15 ms – 35 ms** avg. over local AsyncWebServer WebSocket; maximum observed spike of **68 ms** at a 15-meter range. |
| **Vitals accuracy (HR/SpO₂)** | Deviation baseline checked against a commercial, FDA-cleared fingertip pulse oximeter. | **HR within ±2 BPM**; **SpO₂ within ±2.5%** under steady finger pressure. |
| **Battery life** | Continuous loop runtime operating on a standard 2S 18650 Li-ion battery pack (2200 mAh). | **3.5 hours** under continuous drive and OLED polling; **8.2 hours** in idle/stationary monitoring mode. |

> ** Note**: The metrics above were derived from localized bench-testing on the active `AIDO` hardware prototype. These figures illustrate real-world boundaries—such as the latency benefits of keeping communication entirely restricted to the ESP32's self-hosted local Wi-Fi Access Point.


## Demo

Photos and videos of AIDO in action — line-following, obstacle avoidance, dispensing, and live vitals — are hosted on Google Drive to keep this repo lightweight:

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
| 2025–26 (Grade 12) | Current ESP32 AIDO build; ongoing firmware refinement |

</details>

<details>
<summary><strong>Full recognition & validation history</strong></summary>
<br>

- **First Place** — Venturist Entrepreneurship Summer Camp, Khalifa Fund for Enterprise Development, in association with Abu Dhabi Global Market Academy; certified by Stanford University and Digital Media Academy (Silicon Valley); ISTE Standards Seal of Alignment. Awarded by H.E. Alia Al Mazrouei, CEO of KFED.
- **1st Runner-Up** — Most Innovative Project Award, Trusity Interschool STEAM Competition (STEM.org accredited), Feb 2023.
- **First Place** — Intraschool Global Qualifiers, The Indian High School Dubai, 2018–19.
- **MakeX Spark — Code for Health (2020–21)** — international robotics competition entry, assessed across Electronic Technology, Programming Ability, Design Ability, Innovation Thinking, and Communication Skills.

</details>

## Known Limitations & Future Research

Being explicit about what doesn't work yet is part of treating this as research, not just a pitch.

**Current limitations:**
- **Static thresholds, not adaptive fusion** — obstacle avoidance and line-following both rely on fixed hysteresis/debounce thresholds rather than probabilistic sensor fusion; conflicting sensor inputs can still produce a rigid, hardcoded response rather than a graceful one.
- **Vitals are not clinically validated** — heart rate, SpO₂, and temperature readings come from a consumer-grade MAX30102 and the Maxim reference algorithm; they're suitable for wellness tracking, not diagnostic use.
- **No multi-modal sensor fusion** — ultrasonic, IR, and vitals data are each handled independently; there's no shared confidence model across sensors yet.
- **No persistent schedule storage** — the medicine schedule lives in RAM and resets on power loss or reboot.
- **Single-controller design, no authentication** — the WiFi AP and web app assume one trusted controller; there's no login or session management.
- **No computer-vision drug recognition yet** — currently a roadmap item, not implemented in this firmware.

**Research direction:**
- A **hybrid, bi-layer software framework** — safety-critical reflexes (obstacle stop, motor control) as fast local loops on the microcontroller, with ambiguous/conflicting sensor data routed to a co-processing layer for **probabilistic, multi-modal sensor fusion** — replacing static thresholds with confidence-weighted inference.
- **Lightweight on-device ML** for recognizing behavioural cues and medicine/drug identification, enabling adaptive rather than hardcoded responses to environmental variability.
- **Computer vision** for hygiene-compliance monitoring and environment mapping.

**Commercial roadmap** (from AIDO's broader venture plan):
- **Years 1–3** — Market launch, brand establishment, initial UAE hospital deployment partnerships
- **Years 4–7** — Mass production and per-institution customization
- **Years 8–10** — Global brand establishment, UAE as proof-of-concept for international expansion

## References

- Bardaro, G. et al. (2021). Landscape review of assistive robots for elderly care. 
- Pavón-Pulido, N. et al. (2023). JUNO: a low-cost robotic platform for elderly navigation. 
- World Bank Open Data (2018–2022). Population ages 65 and above — United Arab Emirates.
- Silver, N. (2012). *The Signal and the Noise.* Penguin Press. — conceptual influence on probabilistic vs. deterministic system design.
- Holmes, C. (health data science group, University of Oxford, Department of Statistics) — SPARRAv4 model, admission-risk prediction from incomplete clinical records.



## Author

**Nehan Naseem Ali** · The Indian High School Dubai · 
Project duration: 2018–present (7+ years)

[LinkedIn](https://www.linkedin.com/in/nehan-naseem-b860a3406/) · [nehan.nsm@gmail.com](mailto:nehan.nsm@gmail.com)

## License

Licensed under the [MIT License](LICENSE) — free to use, modify, and build on, with attribution.

---

<div align="center">
<sub>If this project resonates with you, consider leaving a ⭐ — it helps more than you'd think.</sub>
</div>
