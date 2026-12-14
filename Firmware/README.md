| Supported target | ESP32-C6 |
| ---------------- | -------- |

# WaterDispenser firmware

ESP-IDF firmware for a **Zigbee-controlled water dispenser**. The board (ESP32-C6, Zigbee End Device role) drives up to **5 latching solenoid valves** and reports **pressure**, **flow rate** and **battery level** to the coordinator (for example Zigbee2MQTT or Home Assistant ZHA).

## How it works

1. **Valve safety first**: configures the DRV8833 drivers (nSLEEP low before any input is driven) and sends a **close** pulse to all 5 valves, before anything that could block or restart the board. A failed pulse is logged and the remaining valves are still closed; the boot continues.
2. **Boot**: initializes NVS (erased and re-initialized if full or from another version) and the reset button. Holding the button (GPIO14) for 3 s at power-on requests a factory reset: the Zigbee NVRAM is erased when the stack starts, no restart is needed.
3. **Sensors**: starts the flow, pressure and battery modules. Pressure and battery share the ADC1 unit; each takes its first reading immediately.
4. **Zigbee**: creates the endpoints, runs BDB initialization (restores the saved network) and network steering on all channels 11–26 if the device is new. Failed attempts are retried with a back-off from 1 s to 60 s. A "leave without rejoin" from the coordinator erases the network and restarts the device so it can be paired again.
5. **Runtime**: an On/Off command on a valve endpoint opens (ON) or closes (OFF) that valve with a 50 ms pulse; if the pulse fails the attribute is set back to the real valve position. Once on a network, a Zigbee scheduler alarm refreshes the pressure, flow and battery attributes every 10 s.

### Boot sequence

```mermaid
flowchart TD
    A(["Power on"]) --> E["Init DRV8833 GPIOs<br/>drivers in sleep"]
    E --> F["Close pulse<br/>valves 1 to 5"]
    F --> B["NVS init<br/>reset button init"]
    B --> C{"Button on GPIO14<br/>held 3 s?"}
    C -- "yes" --> R["Mark Zigbee NVRAM<br/>for erase"] --> D
    C -- "no" --> D["Zigbee platform config"]
    D --> I["Start flow, pressure<br/>and battery modules"]
    I --> J["Create Zigbee task"]
    J --> K["BDB initialization"]
    K --> N{"Saved network?"}
    N -- "yes" --> M
    N -- "no" --> S["Network steering<br/>channels 11-26"]
    S --> L{"Joined?"}
    L -- "no, retry with back-off" --> S
    L -- "yes" --> M(["Configure reporting<br/>start attribute refresh"])

    classDef danger fill:#ffebe9,stroke:#cf222e,color:#82071e
    classDef ok fill:#dafbe1,stroke:#1a7f37,color:#044f1e
    class R danger
    class M ok
```

### Tasks and data flow

```mermaid
flowchart LR
    subgraph ISR["Interrupt"]
        FISR["Flow ISR<br/>GPIO3 falling edge"]
    end

    subgraph SENSORS["Sensor tasks"]
        FT["flow_sensor_task<br/>every 1 s"]
        PT["adc_PRES task<br/>every 5 s"]
        BT["adc_BATT task<br/>every 60 s"]
    end

    subgraph DATA["Mutex-protected values"]
        FD[("Flow L/min<br/>total litres")]
        PD[("Pressure bar")]
        BD[("Battery V and %")]
    end

    subgraph REPORT["Zigbee scheduler alarm"]
        SR["sensor_update_alarm_cb<br/>every 10 s"]
    end

    ZB["esp_zb_task<br/>Zigbee stack"]

    FISR -- "atomic counter" --> FT --> FD
    PT -- "adc_reader callback" --> PD
    BT -- "adc_reader callback" --> BD
    FD --> SR
    PD --> SR
    BD --> SR
    SR -- "set attribute EP 1, 7, 8" --> ZB
    ZB -- "On/Off command" --> VH["bistable_valve_handler<br/>50 ms pulse"]
```

## Zigbee endpoints

| Endpoint | Function | Clusters |
| -------- | -------- | -------- |
| 1 | General | Basic, Power Configuration (battery 0–200) |
| 2–6 | Valves 1–5 | On/Off (server) |
| 7 | Pressure | Pressure Measurement (ZCL standard: 10 x kPa, 1 bar = 1000; 0x8000 = no valid reading / sensor fault) |
| 8 | Flow | Flow Measurement (ZCL standard: 10 x m³/h, 1 L/min = 0.6; resolution 0.1 m³/h) |

Reporting to the coordinator (0x0000, endpoint 1): minimum 30 s, maximum 600 s. Battery is 0–200 (0.5 % steps), 0xFF until the first reading. The channel mask is set by `ESP_ZB_PRIMARY_CHANNEL_MASK` in `config.h` (all channels by default).

## Hardware and pins (ESP32-C6)

| Function | GPIO |
| -------- | ---- |
| Factory reset button (active low, pull-up) | 14 |
| Flow meter (pulses, falling edge) | 3 |
| Pressure sensor (ADC1_CH1, 0.5–2.5 V = 0–2.5 bar) | 1 |
| Battery (ADC1_CH2, 1:2 divider, 3.0–4.2 V) | 2 |
| Shared DRV8833 nSLEEP | 4 |
| Valve 1 (DRV1 A) | 5 / 6 |
| Valve 2 (DRV1 B) | 7 / 0 |
| Valve 3 (DRV2 A) | 21 / 22 |
| Valve 4 (DRV2 B) | 15 / 18 |
| Valve 5 (DRV3 A) | 19 / 20 |
| DRV8833 nFAULT (not read yet) | 23 |

All pins are defined in `main/include/config.h`.

## Code structure

| File | Role |
| ---- | ---- |
| `main/main.c` | Startup, Zigbee endpoints and clusters, On/Off command handling, report tasks |
| `main/bistable_valve_handler.c` | Drives the 5 latching valves through 3 DRV8833 (open/close pulse, driver sleep) |
| `main/flow_sensor.c` | Pulse counting in an ISR, L/min and total litres (K = 72 pulses/L) |
| `main/adc_reader.c` | Generic ADC reader (oneshot + curve-fitting calibration) with task and callback |
| `main/pressure_sensor.c` | Linear voltage → bar conversion on top of `adc_reader` |
| `main/battery_sensor.c` | Battery voltage, 0–100 % and Zigbee 0–200 scale on top of `adc_reader` |
| `main/gpio_button_handler.c` | Factory reset button |
| `main/include/config.h` | Pins, endpoints, channel and Zigbee parameters |
| `partitions.csv` | NVS, 1.5 MB factory app, `zb_storage`, `zb_fct` |

Every sensor has a `DEFAULT_*_SIMULATE_DATA` flag in its header to generate random data without hardware.

## Build and flash

Requires ESP-IDF 5.4.1 or newer; the Zigbee libraries (`esp-zigbee-lib`, `esp-zboss-lib` 1.6.4) are downloaded by the Component Manager.

```bash
idf.py set-target esp32c6
idf.py build
idf.py -p <PORT> erase-flash      # recommended on first flash or to change network
idf.py -p <PORT> flash monitor    # Ctrl-] to exit
```

## Known issues

- **Valve pulses run in the Zigbee task**: each On/Off command blocks the stack for about 60 ms. Fine for single commands; move pulses to a dedicated task if sequences are added.
- **Flow resolution**: the standard Flow Measurement cluster has a resolution of 0.1 m³/h (about 1.7 L/min). A finer value would need a manufacturer-specific attribute.
- **Basic cluster**: version numbers and date code are placeholder values. The Identify cluster is not implemented.
- **Pins**: GPIO4, 5 and 15 are ESP32-C6 strapping/JTAG pins. Since PCB rev 0.2 nSLEEP (GPIO4) has a 100k pull-down (R17) and valve 2 IN2 moved from GPIO9 (BOOT) to GPIO0. GPIO15 (valve 4 IN1) still sees the DRV8833 internal pull-down at boot: check it on the prototype.
- Valve state is not saved: at every restart the valves are closed and the On/Off attributes start from OFF.
- nFAULT (GPIO23) is not read yet. The factory reset button is read only at power-on.
- The device declares itself battery powered but is an always-on End Device (no sleep): see the low-power notes before running on battery.
- The `*_deinit()` functions are not used yet and still stop tasks with `vTaskDelete()`; they will be reworked in the RAII refactoring.

## Claude Code configuration

This folder has its own `CLAUDE.md` and `.claude/` (rules, skills and agents for ESP-IDF, Zigbee, RAII in C and low power): see the [main README](../README.md).
