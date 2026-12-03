# Validation and limitations

The original report documents Wokwi circuit simulation (printed pp. 66–69), group dashboard operation (pp. 71–73) and latency observations (pp. 76, 80). No physical ESP32 measurements were provided.

| Case | Original firmware expected behavior |
|---|---|
| Valid temperature >50 °C or gas ADC >1800 | LED ON, motor OFF regardless of web request |
| 0 < distance <60 cm | Motor OFF; obstacle alone does not force LED ON |
| No danger, no near obstacle, motor command 1 | Motor ON |
| No danger, motor command 0 | Motor OFF |
| No danger, LED command 1/0 | LED follows request |

The original firmware treats NaN temperature as no temperature alarm and a missing ultrasonic echo (0 cm) as no obstacle. Network requests may block sensing; no command expiry or independent safety interlock exists. These limitations are intentionally retained for fidelity to the academic implementation. Do not use this firmware for real safety-critical devices. Local demo is a packaging addition (serial commands in place of web commands); it has not been simulated here. No fresh PlatformIO firmware build, Wokwi run or live Firebase round trip has been performed. The historic screenshots do not validate new packaging changes.
