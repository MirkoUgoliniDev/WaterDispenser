| Supported target | ESP32-C6 |
| ---------------- | -------- |

# WaterDispenser firmware

ESP-IDF firmware for a **Zigbee-controlled water dispenser**. The board (ESP32-C6, Zigbee End Device role) drives up to **5 latching solenoid valves** and reports **pressure**, **flow rate** and **battery level** to the coordinator (for example Zigbee2MQTT or Home Assistant ZHA).

## How it works

1. **Boot**: initializes NVS and the reset button. If the button (GPIO14) is held at power-on, the Zigbee NVRAM is erased and the board restarts (factory reset).
2. **Valve safety**: configures the DRV8833 drivers and sends a **close** pulse to all 5 valves. If one close pulse fails, the boot stops.
3. **Sensors**: starts the flow, pressure and battery modules, each with its own FreeRTOS task.
4. **Zigbee**: creates the endpoints, joins the network (network steering on channel 11, retried on failure) and configures attribute reporting.
5. **Runtime**: an On/Off command on a valve endpoint opens (ON) or closes (OFF) that valve with a 50 ms pulse. Every 10 s the pressure, flow and battery attributes are updated.

### Boot sequence

```mermaid
flowchart TD
    A(["Power on"]) --> B["nvs_flash_init<br/>reset button init"]
    B --> C{"Button on GPIO14<br/>held?"}
    C -- "yes" --> R["Erase Zigbee NVRAM"] --> RS(["Restart"])
    C -- "no" --> D["Zigbee platform config"]
    D --> E["Init DRV8833 GPIOs<br/>drivers in sleep"]
    E --> F["Close pulse<br/>valves 1 to 5"]
    F --> G{"All valves<br/>closed?"}
    G -- "no" --> H(["Boot halted<br/>ESP_ERROR_CHECK"])
    G -- "yes" --> I["Start flow, pressure<br/>and battery modules"]
    I --> J["Create Zigbee, battery<br/>and sensor report tasks"]
    J --> K["Network steering<br/>channel 11"]
    K --> L{"Joined?"}
    L -- "no, retry" --> K
    L -- "yes" --> M(["Configure reporting<br/>normal operation"])

    classDef danger fill:#ffebe9,stroke:#cf222e,color:#82071e
    classDef ok fill:#dafbe1,stroke:#1a7f37,color:#044f1e
    class H,R danger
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

    subgraph REPORT["Report tasks"]
        SR["sensor_report_task<br/>every 10 s"]
        BR["battery_update_task<br/>every 10 s"]
    end

    ZB["esp_zb_task<br/>Zigbee stack"]

    FISR -- "atomic counter" --> FT --> FD
    PT -- "adc_reader callback" --> PD
    BT -- "adc_reader callback" --> BD
    FD --> SR
    PD --> SR
    BD --> BR
    SR -- "set attribute EP 7, 8" --> ZB
    BR -- "set attribute EP 1" --> ZB
    ZB -- "On/Off command" --> VH["bistable_valve_handler<br/>50 ms pulse"]
```

## Zigbee endpoints

| Endpoint | Function | Clusters |
| -------- | -------- | -------- |
| 1 | General | Basic, Power Configuration (battery 0–200) |
| 2–6 | Valves 1–5 | On/Off (server) |
| 7 | Pressure | Pressure Measurement (value = bar x 100, see known issues) |
| 8 | Flow | Flow Measurement (value = L/min x 100, see known issues) |

Reporting to the coordinator (0x0000, endpoint 1): minimum 30 s, maximum 600 s. The channel is set by `ESP_ZB_PRIMARY_CHANNEL_MASK` in `config.h`.

## Hardware and pins (ESP32-C6)

| Function | GPIO |
| -------- | ---- |
| Factory reset button (active low, pull-up) | 14 |
| Flow meter (pulses, falling edge) | 3 |
| Pressure sensor (ADC1_CH1, 0.5–2.5 V = 0–2.5 bar) | 1 |
| Battery (ADC1_CH2, 1:2 divider, 3.0–4.2 V) | 2 |
| Shared DRV8833 nSLEEP | 4 |
| Valve 1 (DRV1 A) | 5 / 6 |
| Valve 2 (DRV1 B) | 7 / 9 |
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

- **Shared ADC unit**: `adc_reader` creates a new ADC1 oneshot unit for every sensor. With real hardware the second sensor (battery) fails to initialize because ADC1 is already in use; simulation mode hides the problem.
- **Zigbee start-up**: on `SKIP_STARTUP` the code starts network steering directly instead of `ESP_ZB_BDB_MODE_INITIALIZATION`, and does not handle `DEVICE_FIRST_START` / `DEVICE_REBOOT`, so a rejoin after reboot may not restore the saved network correctly.
- **Zigbee thread safety**: `sensor_report_task` and `battery_update_task` call `esp_zb_zcl_set_attribute_val` without `esp_zb_lock_acquire()` / `esp_zb_lock_release()`, and start before the stack is ready.
- **Steering retry**: on failure the join is retried immediately, with no delay (an `esp_zb_scheduler_alarm` with a delay is better).
- **Basic cluster**: for the `SW Build ID` the code writes the length into `DateCode[0]` instead of `BuildID[0]`, so both Date Code and Build ID are wrong. Version numbers and date code are placeholder values.
- **ZCL scales**: the standard is Pressure MeasuredValue = 10 x kPa (1 bar = 1000) and Flow MeasuredValue = 10 x m³/h; the firmware sends bar x 100 and L/min x 100, so standard coordinators show wrong values.
- **Valve command errors**: if a valve pulse fails, the On/Off command still reports success.
- **DRV8833 wake-up**: with `CONFIG_FREERTOS_HZ=100`, `pdMS_TO_TICKS(2)` is 0, so the driver wake-up delay is skipped.
- **Pins**: GPIO4, 5, 9 and 15 are ESP32-C6 strapping pins; check that the DRV8833 levels do not change the boot mode.
- Valve state is not saved: at every restart the valves are closed and the On/Off attributes start from OFF.
- The factory reset button is read only at power-on; `gpio_handler_init_all()` is unused. nFAULT (GPIO23) is not read yet.
- The device declares itself battery powered but is an always-on End Device (no sleep): consider power consumption or a Sleepy End Device configuration.

## Claude Code configuration

The `.claude/` folder (agents, skills, rules) is in the repository root: see the [main README](../README.md).
