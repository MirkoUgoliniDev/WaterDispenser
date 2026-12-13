# WaterDispenser

Open-source **Zigbee-controlled water dispenser**. An **ESP32-C6** board, acting as a Zigbee End Device, drives up to **5 latching (bistable) solenoid valves** through three DRV8833 H-bridge drivers and reports **water pressure**, **flow rate** and **battery level** to a Zigbee coordinator such as Zigbee2MQTT or Home Assistant ZHA.

> **Status: work in progress.** The firmware runs, but has known issues (see [Firmware/README.md](Firmware/README.md#known-issues)). The PCB is an unrouted draft (rev 0.1) and has **not** been manufactured or tested yet. Do not order boards from this revision.

## Features

- 5 independent latching valves, each exposed as a Zigbee **On/Off** endpoint (ON = open, OFF = close).
- Short pulse drive (50 ms) for latching valves: the drivers sleep between commands, so the valves draw no current when idle.
- All valves are driven **closed at every boot** for safety.
- Water **pressure** (analog 0.5–2.5 V sensor) and **flow rate** (pulse flow meter) reporting.
- Li-ion 1S **battery** monitoring through the Zigbee Power Configuration cluster.
- Factory reset button to leave the Zigbee network.
- Simulation mode for every sensor, to test the Zigbee side without hardware.

## System overview

```mermaid
flowchart LR
    subgraph HOME["Home automation"]
        HA["Home Assistant<br/>Zigbee2MQTT / ZHA"]
        COORD["Zigbee coordinator"]
        HA <--> COORD
    end

    subgraph BOARD["WaterDispenser board"]
        MCU["ESP32-C6-MINI-1<br/>Zigbee End Device"]
        DRV["3 x DRV8833<br/>H-bridge drivers"]
        BTN["Factory reset<br/>button"]
    end

    subgraph FIELD["Water circuit"]
        V["5 x latching<br/>solenoid valves"]
        PS["Pressure sensor<br/>0.5 - 2.5 V"]
        FS["Flow meter<br/>pulse output"]
    end

    BAT["Li-ion 1S battery"]

    COORD <-- "IEEE 802.15.4<br/>Zigbee 3.0" --> MCU
    MCU -- "IN1 / IN2 / nSLEEP" --> DRV
    DRV -. "nFAULT" .-> MCU
    DRV -- "50 ms pulses" --> V
    PS -- "ADC1 CH1" --> MCU
    FS -- "GPIO3 interrupts" --> MCU
    BAT -- "ADC1 CH2, 1:2 divider" --> MCU
    BTN -- "GPIO14" --> MCU

    classDef mcu fill:#1f6feb,stroke:#0b3d91,color:#ffffff
    classDef drv fill:#8957e5,stroke:#4c2889,color:#ffffff
    classDef sensor fill:#2da44e,stroke:#116329,color:#ffffff
    classDef ext fill:#57606a,stroke:#24292f,color:#ffffff
    class MCU mcu
    class DRV drv
    class PS,FS,V sensor
    class HA,COORD,BAT,BTN ext
```

### Zigbee data model

```mermaid
flowchart TB
    DEV["WaterDispenser<br/>Zigbee End Device"]
    DEV --> EP1["EP 1 - General<br/>Basic + Power Configuration"]
    DEV --> EPV["EP 2 to 6 - Valves 1 to 5<br/>On/Off server"]
    DEV --> EP7["EP 7 - Pressure<br/>Pressure Measurement"]
    DEV --> EP8["EP 8 - Flow<br/>Flow Measurement"]

    EP1 -. "BatteryPercentageRemaining<br/>report 30 s to 600 s" .-> C["Coordinator"]
    EP7 -. "MeasuredValue<br/>report 30 s to 600 s" .-> C
    EP8 -. "MeasuredValue<br/>report 30 s to 600 s" .-> C
    C -- "On / Off / Toggle" --> EPV

    classDef ep fill:#ddf4ff,stroke:#0969da,color:#0a3069
    class EP1,EPV,EP7,EP8 ep
```

### Opening a valve

A latching valve only needs a short pulse to change state: the drivers stay in sleep mode the rest of the time.

```mermaid
sequenceDiagram
    autonumber
    actor User
    participant HA as Home Assistant
    participant C as Coordinator
    participant FW as ESP32-C6 firmware
    participant D as DRV8833
    participant V as Valve

    User->>HA: Turn on "Valve 3"
    HA->>C: On command
    C->>FW: ZCL On/Off - On, endpoint 4
    Note over FW: Zigbee stack sets OnOff = ON<br/>and calls the attribute handler
    FW->>D: nSLEEP = HIGH (wake drivers)
    FW->>D: IN1 = HIGH, IN2 = LOW
    D->>V: Open pulse
    Note over FW,V: 50 ms
    FW->>D: IN1 = LOW, IN2 = LOW (coast)
    FW->>D: nSLEEP = LOW (sleep)
    FW-->>C: Default Response (success)
    C-->>HA: Valve 3 = on
```

### Power supply

```mermaid
flowchart LR
    USB["USB-C<br/>5 V VBUS"] --> LS{"Load sharing<br/>D1 + Q1"}
    BAT["Li-ion 1S<br/>3.0 - 4.2 V"] --> LS
    USB --> CHG["MCP73831<br/>charger 500 mA"] --> BAT
    LS --> VSYS(["VSYS"])
    VSYS --> LDO["AP2112K<br/>3.3 V LDO"] --> V33(["3V3: ESP32-C6, logic"])
    VSYS --> JP1{"JP1"}
    EXT["VM_EXT<br/>max 10.8 V"] --> JP1
    JP1 --> VM(["VM: DRV8833 / valves"])
    VSYS --> SENS(["Sensor supply"])
```

## Repository layout

```
WaterDispenser/
├── Firmware/   # ESP-IDF project (ESP32-C6, Zigbee End Device)
├── PCB/        # KiCad project of the controller board
├── scripts/    # repository utilities
└── .claude/    # Claude Code configuration (agents, skills, rules)
```

| Folder | Content |
| ------ | ------- |
| [`Firmware/`](Firmware/README.md) | ESP-IDF code: latching valves (DRV8833), flow / pressure / battery sensors, Zigbee stack. Pinout, endpoints, build and known issues are in the [firmware README](Firmware/README.md). |
| [`PCB/`](PCB/README.md) | KiCad project of the board: schematic and 100 x 75 mm 2-layer PCB (unrouted draft). |
| `scripts/` | Repository utilities (GitHub settings check). |
| `.claude/` | Rules, skills and a review agent used with [Claude Code](https://claude.com/claude-code) on this repository. |

## Quick start (firmware)

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/get-started/) **5.4.1 or newer**. The Zigbee libraries (`esp-zigbee-lib`, `esp-zboss-lib` 1.6.4) are downloaded automatically by the IDF Component Manager.

```bash
cd Firmware
idf.py set-target esp32c6
idf.py build
idf.py -p <PORT> erase-flash      # first flash, or to leave the Zigbee network
idf.py -p <PORT> flash monitor    # Ctrl-] to exit
```

Then enable pairing ("permit join") on your coordinator: the device joins on channel 11 by default (`Firmware/main/include/config.h`).

## Hardware (PCB)

Open `PCB/WaterDispenser.kicad_pro` with **KiCad 10** (or KiCad 7 and newer). The schematic pins match `Firmware/main/include/config.h`: keep the two aligned when you change one of them. See [PCB/README.md](PCB/README.md) for the blocks and the open points before manufacturing.

## Contributing

Issues and pull requests are welcome. Before opening a pull request:

- build the firmware with `idf.py build` from `Firmware/`;
- keep GPIO pins, Zigbee endpoints and channel only in `Firmware/main/include/config.h`;
- never commit Wi-Fi/Zigbee keys, `build/`, `managed_components/` or `sdkconfig.old`.

Code comments and logs are currently in Italian; contributions in English are welcome.

## License

- **Firmware and software** (everything outside `PCB/`): [MIT License](LICENSE).
- **Hardware design** (`PCB/`): [CERN Open Hardware Licence Version 2 – Strongly Reciprocal](PCB/LICENSE) (CERN-OHL-S-2.0).

Third-party components keep their own licenses: ESP-IDF (Apache-2.0) and the Espressif Zigbee SDK libraries, downloaded at build time by the Component Manager under their own terms.

## Disclaimer

This project controls water valves. A software or hardware fault can leave a valve open and cause flooding. Use it at your own risk, add a mechanical shut-off and test it carefully before leaving it unattended. The software and the hardware are provided "as is", without warranty of any kind (see the licenses).
