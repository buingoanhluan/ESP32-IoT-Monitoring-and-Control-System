# ESP32 IoT Monitoring and Control System

![ESP32](https://img.shields.io/badge/ESP32-Embedded-red) ![C++](https://img.shields.io/badge/C%2B%2B-Arduino-00599c) ![Wokwi](https://img.shields.io/badge/Wokwi-Simulation-1aa39b) ![PlatformIO](https://img.shields.io/badge/PlatformIO-Build-orange) ![Firebase](https://img.shields.io/badge/Firebase-Realtime%20Database-FFCA28) ![JavaScript](https://img.shields.io/badge/JavaScript-Web-F7DF1E)

**An end-to-end IoT prototype integrating an ESP32 simulated in Wokwi, Firebase Realtime Database, and a real-time web dashboard for environmental monitoring, remote actuator control, and bidirectional communication latency evaluation.**

Academic team project · Faculty of Electrical and Electronics Engineering, HCM-UTE · June 2026

<p align="center"><img src="docs/figures/team-dashboard.jpeg" width="800" alt="Original integrated web dashboard"></p>

*Original web dashboard from the group report (Chapter 3). The project was demonstrated in simulation, not on a physical board.*

[Overview](#1-project-overview) · [Architecture](#2-system-architecture) · [Implementation](#3-esp32-firmware-and-wokwi) · [Results](#7-experimental-results) · [Getting started](#9-getting-started) · [Contributions](#11-team-and-individual-contributions)

## 1. Project overview

The Smart Home IoT project investigates how a simulated embedded device can communicate with a browser application through a cloud database. It combines sensor acquisition and actuator control, local OLED feedback, cloud data synchronization, remote operation, and network/application-level latency evaluation.

| Feature | Implementation |
|---|---|
| Environmental monitoring | DHT22 temperature, MQ gas ADC, HC-SR04 distance |
| Local feedback | SSD1306 OLED and warning LED |
| Actuation | A4988 stepper driver and ESP32 hardware PWM |
| Protection logic | Temperature/gas warning override and obstacle-triggered motor stop |
| Cloud communication | Wi-Fi, Firebase Realtime Database, stream and backup polling |
| Web interface | Responsive HTML/CSS/JavaScript dashboard, live sensor and actuator status |
| Remote control | LED ON/OFF and motor RUN/STOP with device acknowledgments |
| Communication evaluation | Packet IDs, command IDs, application RTT, estimated RTT/2, JSON payload size, Wireshark observations |

## 2. System architecture

```mermaid
flowchart LR
  subgraph Device[Embedded layer - Wokwi]
    S[DHT22 / MQ / HC-SR04] --> E[ESP32 firmware]
    E --> O[OLED and warning LED]
    E --> M[A4988 stepper motor]
  end
  subgraph Cloud[Cloud layer]
    F[Firebase Realtime Database]
  end
  subgraph App[Application layer]
    W[Web Dashboard]
    U[User]
    U <-->|Monitoring and control| W
  end
  E <-->|Wi-Fi: telemetry, commands, ACK| F
  F <-->|Realtime data, commands, ACK| W
```

- **Device layer:** reads sensors, computes alarm and obstacle conditions, drives LED/motor, displays status and exchanges data with Firebase.
- **Cloud layer:** maintains shared JSON state for sensor telemetry, requested and executed actuator states, command packets, acknowledgments, and latency results.
- **Application layer:** subscribes to cloud data, renders the monitoring interface, submits commands and computes command round-trip latency.

The device owns the actual actuator state. A remote request is not equivalent to a successfully executed action: local alarm/obstacle conditions can override motor requests and force the warning LED on.

## 3. ESP32 firmware and Wokwi

### 3.1 Circuit design

<p align="center"><img src="docs/figures/wokwi-circuit.png" width="760" alt="Wokwi circuit"></p>

*Original circuit, group report printed p. 66.*

| Component | ESP32 connection | Function |
|---|---|---|
| DHT22 | GPIO 4 | Temperature acquisition |
| MQ gas sensor | ADC GPIO 34 | Raw gas sensor level |
| HC-SR04 | TRIG 5, ECHO 18 | Ultrasonic obstacle distance |
| SSD1306 OLED (128 × 64) | SDA 21, SCL 22; 0x3C | Local monitoring |
| LED + 220 Ω resistor | GPIO 2 | Warning / remote indicator |
| A4988 | STEP 25, DIR 26, ENABLE 27 | Stepper motor control |

### 3.2 Firmware operation

The C++/Arduino firmware reads temperature, analog gas level and ultrasonic echo duration. Distance is calculated as `duration_us * 0.0343 / 2` in centimeters. Hardware PWM generates the STEP pulses independently of software delays; the firmware estimates the step count from pulse timing rather than measuring shaft movement.

| Configuration | Value |
|---|---:|
| STEP frequency | 1 kHz |
| PWM resolution / duty | 8-bit / 128 (~50%) |
| Temperature alarm | > 50 °C |
| Gas alarm | > 1800 ADC counts |
| Obstacle stop | 0 < distance < 60 cm |
| Telemetry interval | 5 s |
| Backup command polling interval | 100 ms |
| ESP-originated latency probe interval | 10 s |
| Latency ACK polling / timeout | 300 ms / 8 s |

These are configured intervals, not guaranteed execution deadlines; network requests can delay the loop.

### 3.3 Local control logic

```text
alarm       = valid_temperature_above_50 OR gas_adc_above_1800
obstacle    = distance_cm > 0 AND distance_cm < 60
LED         = alarm OR remote_led_request
motor       = remote_motor_request AND NOT alarm AND NOT obstacle
```

| Condition | LED output | Motor output |
|---|---|---|
| Normal readings, remote motor RUN | Follows LED request | RUN |
| Normal readings, remote motor STOP | Follows LED request | STOP |
| Temperature or gas alarm | Forced ON | STOP |
| Near obstacle only | Follows LED request | STOP |

This is the original academic logic; invalid temperature and zero-distance readings do not reliably trigger a safe state. See [hardware notes](docs/hardware.md) and [validation limitations](docs/validation.md).

## 4. Firebase Realtime Database

Firebase is the shared communication layer, not a replacement for the ESP32's local control logic. The device publishes sensor readings and executed states; the browser subscribes to changes and writes requested states and command packets. ID-matched ACKs enable application-level latency evaluation.

| Database path | Purpose | Writer |
|---|---|---|
| `/HeThongGiamSat` | Sensor telemetry, warnings, actual LED/motor state, step estimate | ESP32 |
| `/nut_nhan_led`, `/nut_nhan_motor` | Requested binary actuator states | Web |
| `/ControlCommand/latest`, `/ControlCommand/byButton/*` | Structured command packets | Web |
| `/CommandLatency/request` | Command latency request | Web |
| `/CommandLatency/ack` | Execution acknowledgment | ESP32 |
| `/CommandLatency/result/*`, `/CommandLatency/result_latest` | Measured command RTT and payload metrics | Web |
| `/LatencyTest/esp_to_web/request` | Device-originated latency probe | ESP32 |
| `/LatencyTest/esp_to_web/ack` | Probe acknowledgment | Web |
| `/LatencyTest/esp_to_web/result` | Device-computed latency result | ESP32 |

The firmware uses a Firebase stream with periodic backup polling. The web uses realtime listeners (`onValue`) and database writes (`set`). The original path names and command fields are retained for interoperability. See the [Firebase layer documentation](firebase/README.md) and [interface reference](docs/firebase_interface.md).

The repository includes the device and web client implementations, but no live Firebase project export or original security rules were supplied. Credentials are intentionally excluded.

## 5. Web Dashboard

The team developed a Vietnamese-language dashboard using HTML, CSS, JavaScript and the Firebase Web SDK. It uses responsive card layouts, status indicators and animated actuator icons.

| Monitoring | Remote operation |
|---|---|
| ![Dashboard](docs/figures/team-dashboard.jpeg) | ![Dashboard safe operation](docs/figures/team-dashboard-safe.jpeg) |

*Original integrated dashboard, Chapter 3 of the group report (printed pp. 71–73).*

The interface displays temperature, distance, gas ADC, alarm conditions, LED/motor status, Firebase status and a clock. Four buttons submit LED ON/OFF and motor RUN/STOP commands. A telemetry latency panel shows packet IDs and RTT/2; a separate table displays command latency and acknowledged execution state for each button.

The supplied `index.html` and `style.css` retain the original UI. The inline script from the complete HTML is extracted into `dashboard.js`; an alternate supplied `data.js` is preserved under `web/legacy/` and is not loaded concurrently. The logo and Firebase configuration template are included. See [web setup](web/README.md).

## 6. Bidirectional communication and latency measurement

### 6.1 ESP32 → Web → ESP32

```mermaid
sequenceDiagram
  participant E as ESP32
  participant F as Firebase RTDB
  participant W as Web Dashboard
  E->>F: Probe (packet ID, payload bits)
  F-->>W: Realtime request update
  W->>F: ACK (matching ID, payload bits)
  F-->>E: Read matching ACK
  E->>F: RTT and RTT/2 result
  F-->>W: Display result
```

The ESP32 records a send timestamp, matches the returned ACK to its packet ID, and calculates the elapsed time on its own clock. Missing ACKs time out after the configured 8 s interval when checked by the loop.

### 6.2 Web → ESP32 → Web

```mermaid
sequenceDiagram
  participant W as Web Dashboard
  participant F as Firebase RTDB
  participant E as ESP32
  W->>F: Control state and ID-tagged command
  F-->>E: Stream / polling update
  E->>E: Evaluate command and local constraints
  E->>F: ACK with executed state
  F-->>W: Matching command ACK
  W->>W: Compute RTT and update table
```

The browser measures elapsed time with `performance.now()` and associates the ACK with the pending command ID. In both directions, `RTT = t_ack - t_send` and `RTT/2` estimates one-way latency only under a simplifying symmetry assumption. JSON bit counts represent serialized application payloads, not TCP/TLS wire sizes.

## 7. Experimental results

All observations below are historical **team results** from the June 2026 report; the packaging changes have not been benchmarked again.

### 7.1 Wokwi functional simulation

| OLED startup | OLED warning state |
|---|---|
| ![Startup](docs/figures/oled-startup.png) | ![OLED warning](docs/figures/oled-warning.png) |

| High gas ADC | High temperature |
|---|---|
| ![Gas warning](docs/figures/gas-warning.png) | ![Temperature warning](docs/figures/temperature-warning.png) |

<p align="center"><img src="docs/figures/safe-operation.png" width="680" alt="Wokwi normal operation"></p>

*Normal operation with safe readings; group report printed pp. 67–69. These screenshots demonstrate simulated behavior, not physical motor measurements.*

### 7.2 Data transmission latency

| Metric | Reported value |
|---|---:|
| Packet ID | 86 |
| ESP32–Web–ESP32 RTT | 500 ms |
| Estimated one-way latency | 250 ms |
| Displayed historical average RTT/2 | 294.47 ms |
| ESP32 probe payload / Web receive payload | 744 / 744 bits |
| Web ACK payload / ESP32 receive payload | 1144 / 1144 bits |

![Telemetry latency panel](docs/figures/telemetry-latency.png)

*Group report, printed p. 76. Raw sample series unavailable.*

### 7.3 Control command latency

| Command | RTT (ms) | Estimated RTT/2 (ms) | Command payload (bits) | ACK payload (bits) |
|---|---:|---:|---:|---:|
| LED ON | 5937.40 | 2968.70 | 1576 | 2488 |
| LED OFF | 4876.70 | 2438.35 | 1584 | 2496 |
| Motor ON | 8522.70 | 4261.35 | 1688 | 2600 |
| Motor OFF | 1853.60 | 926.80 | 1696 | 2608 |

![Command latency panel](docs/figures/command-latency.png)

*Group report, printed p. 80. One displayed observation per command; not a statistical distribution.* The measured RTT varies substantially and includes cloud writes, polling and processing. The integrated system demonstrates acknowledgment-based control, but the observed latencies do not establish real-time guarantees.

### 7.4 Wireshark observations

The report describes TLS/HTTPS traffic on TCP port 443, a selected send-to-ACK interval of 31.61 ms, and two retransmission-related observations among 1,273 captured packets (0.157%, printed pp. 84–85). This is a reported capture statistic, not a verified application packet-loss rate. The raw packet capture was not provided. Matching JSON sizes likewise does not establish payload integrity or absence of loss.

Transcribed numerical results are available in [results/](results/).

## 8. Repository structure

```text
ESP32-IoT-Monitoring-and-Control-System/
├── src/main.cpp                 # ESP32 firmware
├── include/secrets.example.h    # Device configuration template
├── diagram.json                 # Original Wokwi circuit
├── wokwi.toml                   # Wokwi simulator settings
├── platformio.ini              # Build and pinned dependencies
├── firebase/README.md           # Cloud layer, schema and deployment limits
├── web/
│   ├── index.html               # Dashboard UI
│   ├── style.css                # Original stylesheet
│   ├── dashboard.js             # Firebase listeners, control and ACK logic
│   ├── firebase-config.example.js
│   ├── logo.webp
│   ├── legacy/data.js           # Alternate supplied script (not loaded)
│   └── README.md
├── docs/
│   ├── figures/                 # Original team report screenshots
│   ├── hardware.md
│   ├── firebase_interface.md
│   └── validation.md
├── results/
│   ├── telemetry_latency.csv
│   ├── command_latency.csv
│   └── README.md
├── CONTRIBUTORS.md
├── .gitignore
└── README.md
```

## 9. Getting started

### Prerequisites

- VS Code with PlatformIO IDE and Wokwi Simulator extensions (a suitable Wokwi account/license may be required).
- ESP32 Arduino toolchain and project libraries installed by PlatformIO.
- A modern browser and Python 3 for serving the dashboard locally.
- An authorized private Firebase project for integrated testing; no cloud account is needed for local Wokwi mode.

### A. Standalone Wokwi simulation

1. Open the repository root in VS Code and run `pio run -e esp32dev` or use PlatformIO Build.
2. Open `diagram.json` and start Wokwi simulation. Firmware paths are specified in `wokwi.toml`.
3. Open the simulator serial monitor at 115200 baud. Use `m` (motor run), `s` (motor stop), `l` (LED on), `o` (LED off).
4. Adjust the simulated sensors to check the thresholds. The original distance begins below the stop threshold; set it above 60 cm before requesting motion with safe temperature and gas values.

Local serial control is a later repository-packaging addition, not an original group experiment. Cloud support is disabled when `include/secrets.h` is absent.

### B. Full-system integration

The original integration uses legacy device authentication and lacks browser user authentication. For a secure live test, first arrange authorized backend access, authenticated browser access, and appropriate database rules with the Firebase owner. No deployable authentication/rules configuration is included. Do not enable public database access.

1. Review [Firebase setup and schema](firebase/README.md). Use a new or explicitly authorized private test backend, never the exposed original credentials.
2. Copy `include/secrets.example.h` to `include/secrets.h` locally and configure the ESP32 backend. Initialize both requested actuator states to zero in the authorized backend before connecting.
3. Copy `web/firebase-config.example.js` to `web/firebase-config.js` and use the corresponding web SDK settings (not a database secret).
4. From the repository root run `python -m http.server 8000 --directory web` and open `http://localhost:8000` in a browser.
5. Rebuild the ESP32 firmware, start Wokwi and verify telemetry, four command buttons, local overrides and ID-matched ACK results using the same authorized database.

These are integration steps, not a claim of a tested or production-ready deployment. See [web/README.md](web/README.md).

## 10. Limitations and future work

- Simulation only: physical sensor accuracy, electrical levels, motor supply and hardware reliability have not been validated.
- The original device control loop can block on networking; missing echoes, invalid temperature and stale commands require stronger fault handling before real-world use.
- The original browser/backend design needs authentication, access control, and improved command lifecycle handling. The legacy Firebase client is retained for source compatibility.
- Further experiments should gather repeated RTT samples, distinguish application timeouts from TCP retransmissions, and evaluate alternative command/ACK strategies.
- The report proposes real ESP32 hardware, additional sensors, historical charts, notifications, mobile access and communication optimization.

See [validation notes](docs/validation.md). The original report describes integrated experiments; the revised package has not been rebuilt or rerun in PlatformIO, Wokwi or Firebase. It is an academic prototype, not a safety-certified controller.

## 11. Team and individual contributions

This repository presents the **complete team project**. The individual portfolio contribution is distinguished below.

| Team member | Contribution |
|---|---|
| **[Bùi Ngô Anh Luân](https://github.com/buingoanhluan)** | Wokwi circuit design and simulation; ESP32 device-side firmware, sensor acquisition, OLED feedback, LED and hardware PWM motor control, local warning/obstacle logic, and the device side of the integrated communication interface. |
| **[Lê Văn Hậu](https://github.com/lvhau671-crypto)** and Võ Gia Triết | Firebase Realtime Database and Web Dashboard development (collective teammate scope; individual division not specified). |
| All three members | Integrated system, group report and historical project evaluation. |

### My contribution — Bùi Ngô Anh Luân

My work focused on the Wokwi/ESP32 embedded subsystem. I implemented and simulated the circuit, acquired sensor data via GPIO/ADC, drove the OLED and warning LED, generated STEP pulses using ESP32 hardware PWM, and implemented the device-side control conditions. The firmware communicates with the team's Firebase and browser components. I did **not** design the Firebase backend or web dashboard; those components are credited to my teammates.

See [CONTRIBUTORS.md](CONTRIBUTORS.md). Configuration isolation, documentation, and the optional local serial demo are later assisted packaging changes, not claims about the original individual work.

## 12. Academic reference and credits

Group report: *Thiết kế hệ thống truyền nhận dữ liệu từ Wokwi đến Web Dashboard thông qua Firebase* (June 2026). Faculty of Electrical and Electronics Engineering, Trường Đại học Công nghệ Kỹ thuật TP.HCM (HCM-UTE). Supervisor: ThS. Trịnh Quốc Thanh.

The complete report is not bundled because it contains student IDs and original connection credentials. Selected non-credential figures are included with source captions. The team source, screenshots and university logo should be published only with the relevant permissions. No open-source license is assumed for shared or third-party material. The old database secret should be revoked by the Firebase owner before sharing the project.
