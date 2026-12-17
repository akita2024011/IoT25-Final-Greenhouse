# Greenhouse Guardian

**Greenhouse Guardian** is a one-person IoT project prototype for remotely monitoring and controlling a small greenhouse. An ESP32 reads soil-moisture, light, temperature, and humidity sensors, then publishes telemetry over MQTT. A phone MQTT client can monitor readings and send remote commands.

## What it does

- Publishes sensor readings and actuator states every 5 seconds.
- Receives remote MQTT commands to switch between automatic/manual mode and control the pump, grow light, and fan.
- In automatic mode, runs the pump in short, timed pulses when soil is dry, turns on the grow light when ambient light is low, and enables ventilation when the temperature is high.
- Publishes retained device status and an offline Last Will message.

In the Wokwi simulation, LEDs represent the pump, grow light, and fan outputs. A potentiometer emulates an analog soil-moisture sensor; the photoresistor and DHT22 provide light and climate readings. For physical hardware, drive pumps and lamps through suitable relay/MOSFET modules—never directly from ESP32 GPIO pins.

## MQTT phone interface

Connect an MQTT client to the course broker:

- Host: `turin.iotserver.uz`
- Port: `2890`
- MQTT username: set in `include/secrets.h` (copy the example first)
- MQTT password: set in `include/secrets.h` (never commit this file)

Subscribe to `ttpu/nazirov/greenhouse/#`. Publish plain-text commands to `ttpu/nazirov/greenhouse/cmd`:

| Payload | Action |
|---|---|
| `mode:auto` | Enable automatic control |
| `mode:manual` | Disable automatic control |
| `pump:on` / `pump:off` | Manually control the pump; switches to manual mode |
| `light:on` / `light:off` | Manually control grow light; switches to manual mode |
| `fan:on` / `fan:off` | Manually control fan; switches to manual mode |
| `status` | Publish current status and sensor readings immediately |

Readable Russian summaries are published on `ttpu/nazirov/greenhouse/summary`. JSON telemetry is on `ttpu/nazirov/greenhouse/telemetry`, and device state is on `ttpu/nazirov/greenhouse/status`.

## Wokwi pin map

| Part | ESP32 pin |
|---|---:|
| Soil-moisture simulator potentiometer | GPIO 34 |
| Photoresistor analog output | GPIO 33 |
| DHT22 data | GPIO 15 |
| Pump indicator LED | GPIO 26 |
| Grow-light indicator LED | GPIO 27 |
| Fan indicator LED | GPIO 14 |

The potentiometer and photoresistor readings are shown as relative percentages for the prototype. Calibrate sensor endpoints before using real sensors.
GPIO 15 is used to match the Wokwi DHT22 example wiring. For a physical bare DHT22 sensor, add a 10 kΩ pull-up between DATA and 3.3 V; some breakout modules already include one.

## Build and run

1. Open this folder in VS Code with PlatformIO and Wokwi extensions installed.
2. Build the `esp32dev` PlatformIO environment.
3. Start the Wokwi simulation and wait for `Connecting to MQTT...connected`.
4. In the mobile MQTT client, subscribe to the telemetry topic and publish a command to the command topic.
5. Turn the soil and light potentiometers in Wokwi and observe telemetry changes.

## Presentation outline

1. **Problem:** Greenhouse conditions are easy to miss when nobody is nearby.
2. **Solution:** Greenhouse Guardian provides remote sensor monitoring and actuator control.
3. **Architecture:** Wokwi sensors → ESP32 → Wi-Fi/MQTT broker → phone MQTT client; commands return through MQTT.
4. **Automation and safety:** Dry-soil watering uses a 2-second pulse and 15-second cooldown; light and fan respond to configured thresholds.
5. **Live demo:** Show telemetry, change simulated soil/light readings, switch manual/automatic mode, and remotely toggle each output.
6. **Limitations and next steps:** Calibrate real sensors, connect relay drivers, and add authentication/alerting for deployment.


## Local credentials

Copy `include/secrets.example.h` to `include/secrets.h` and enter your Wi-Fi/MQTT settings there. The real `secrets.h` is ignored by Git; do not commit it.
