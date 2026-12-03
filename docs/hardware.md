# Hardware and simulation notes

The pin mapping and Wokwi diagram come from the supplied project. The diagram is unchanged, including its original author metadata, starting ultrasonic distance of 2 cm and simulated 5 V VMOT wiring. It is intended only for simulation.

For real hardware:

- A typical A4988 carrier requires an 8–35 V motor supply on VMOT, not the ESP32's 5 V pin; choose voltage/current appropriate for the motor and carrier. Use common grounds, suitable local bulk capacitance, set the current limit correctly and do not connect/disconnect motor coils under power. See [Pololu A4988 documentation](https://www.pololu.com/product/1182).
- Use a suitable pull-up on ENABLE to keep the driver disabled during ESP32 reset, and independent emergency-stop circuitry where needed. Fixed 1 kHz STEP with no acceleration ramp can stall a real motor.
- A conventional 5 V HC-SR04 needs safe level conversion on ECHO before connecting to the ESP32. Verify the actual module's supply and logic specifications; the 3.3 V Wokwi connection is not proof of physical compatibility.
- Verify the gas module's heater/supply requirements and scale its analog output to the ESP32 ADC range. The firmware's ADC threshold is a raw count, not a calibrated concentration or certified gas alarm.
- Use appropriate DHT22 pull-up, OLED I2C pull-ups and power decoupling. Check GPIO boot strapping behavior on the specific board.
- No position encoder, actual rotation measurement, independent watchdog interlock or certified alarm is provided.
