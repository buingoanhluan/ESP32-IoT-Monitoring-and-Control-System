# Firebase Realtime Database layer

Firebase is the central data synchronization layer for the full academic team project. The database and dashboard were developed by teammates; the ESP32 implements the device-side client. This document describes the paths observed in the supplied firmware and dashboard. It is not a Firebase export or a deployed server.

## Data ownership and structure

```text
/
├── HeThongGiamSat/             # ESP32 telemetry and executed states
│   ├── nhiet_do
│   ├── khi_gas
│   ├── khoang_cach
│   ├── vat_can_gan
│   ├── so_buoc_quay
│   ├── canh_bao_nguy_hiem
│   ├── trang_thai_motor
│   ├── trang_thai_den
│   ├── lenh_den_web
│   └── nguon_den
├── nut_nhan_led               # Web request: 0 or 1
├── nut_nhan_motor             # Web request: 0 or 1
├── ControlCommand/
│   ├── latest
│   └── byButton/              # LED_ON, LED_OFF, MOTOR_ON, MOTOR_OFF
├── CommandLatency/
│   ├── request                # Web command packet
│   ├── ack                    # ESP32 execution response
│   ├── result/                # Web-computed per-button latency
│   └── result_latest
└── LatencyTest/esp_to_web/
    ├── request                # ESP32 probe
    ├── ack                    # Web response
    └── result                 # ESP32-computed RTT
```

Telemetry contains numeric readings and numeric 0/1 status flags; `nguon_den` indicates the LED source (`AUTO_CANH_BAO`, `WEB`, or `OFF`). Gas readings are raw ADC counts and step counts are estimates. Command packets use IDs, device/action names, button labels and requested values. ACKs report the matching ID and executed state. See [interface notes](../docs/firebase_interface.md) and the [firmware](../src/main.cpp) / [dashboard script](../web/dashboard.js) for exact fields.

## Configuration and access

The original system uses a device database secret and a separate browser SDK configuration. Both original configurations have been removed. Use the local, gitignored configuration files described in the [root README](../README.md) and [web README](../web/README.md). Initialize the two actuator command values to zero in an authorized test instance before starting the device. The original source uses root stream access and does not implement browser authentication; appropriate authentication and least-privilege database access rules require further implementation. Never enable public read/write rules just to make the example work. No original database export, access rules, service account, or live project credentials were provided for publication. No deployable Firebase backend or security rules are claimed.
