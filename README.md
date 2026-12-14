<div align="center">

# 💧 WaterDispenser

**Five water valves, one tiny Zigbee board, zero idle current.**

An open-source, battery-friendly controller for latching solenoid valves, built on the **ESP32-C6**, which joins your smart home as a native **Zigbee 3.0** device.

[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-%E2%89%A5%205.4.1-E7352C?logo=espressif&logoColor=white)](https://docs.espressif.com/projects/esp-idf/)
[![Target](https://img.shields.io/badge/target-ESP32--C6-1f6feb)](https://www.espressif.com/en/products/socs/esp32-c6)
[![Zigbee](https://img.shields.io/badge/Zigbee-3.0%20End%20Device-EB0443?logo=zigbee&logoColor=white)](https://csa-iot.org/all-solutions/zigbee/)
[![KiCad](https://img.shields.io/badge/KiCad-10-314CB0?logo=kicad&logoColor=white)](https://www.kicad.org/)
[![FreeCAD](https://img.shields.io/badge/FreeCAD-parametric%20case-729FCF?logo=freecad&logoColor=white)](https://www.freecad.org/)
[![Firmware license: MIT](https://img.shields.io/badge/firmware-MIT-2da44e)](LICENSE)
[![Hardware license: CERN-OHL-S-2.0](https://img.shields.io/badge/hardware-CERN--OHL--S--2.0-0b7285)](PCB/LICENSE)

<img src="assets/board_3d.png" alt="3D render of the WaterDispenser controller board" width="760">

<sub>Controller board, rev 0.2: 60 × 42 mm, 2 layers, ready for JLCPCB assembly.</sub>

</div>

---

## ✨ Why WaterDispenser?

Most smart valves are mains powered, cloud bound or limited to a single outlet. WaterDispenser drives **five independent latching valves** from a single Li-ion cell: a latching valve needs power only for a **50 ms pulse** to switch, then holds its position on its own. Between commands the drivers sleep and the valves draw **nothing**.

| | |
| --- | --- |
| 🚰 **5 independent valves** | Each valve is a Zigbee **On/Off** endpoint: ON opens it, OFF closes it. Group them, schedule them, automate them. |
| ⚡ **Pulse drive, zero idle current** | Three DRV8833 H-bridges and an on-demand **MT3608 boost (≈ 4.7 V)** fire a short pulse, then everything goes back to sleep. |
| 🛡️ **Safe by design** | Every valve is **driven closed at boot**. nSLEEP is pulled down in hardware, so the drivers cannot glitch during reset. Below **3.4 V** the battery is too weak for a clean pulse, so opening is refused. |
| 📈 **Pressure & flow telemetry** | Standard ZCL **Pressure Measurement** and **Flow Measurement** clusters: no custom converter is needed to read the values. |
| 🔋 **Li-ion powered** | USB-C charging (MCP73831), automatic USB/battery load sharing, battery level reported through **Power Configuration**. |
| 🏠 **Works with your hub** | A plain Zigbee 3.0 End Device: pair it with Zigbee2MQTT, Home Assistant ZHA or any standard coordinator. **No cloud, no Wi-Fi.** |
| 🧰 **Fully open** | ESP-IDF firmware, KiCad 10 schematic and PCB, JLCPCB production files and a parametric FreeCAD enclosure, all in this repository. |

## 🖼️ Gallery

<table>
  <tr>
    <td align="center" width="50%">
      <img src="assets/pcb_top.png" alt="Top view of the routed PCB" width="100%"><br>
      <sub><b>Routed PCB, top view.</b> USB-C and battery on the left, ESP32-C6 module with its antenna overhanging the edge, five JST XH valve connectors along the bottom.</sub>
    </td>
    <td align="center" width="50%">
      <img src="Case/out/preview.png" alt="Exploded view of the 3D-printed enclosure" width="100%"><br>
      <sub><b>Water-resistant 3D-printed enclosure.</b> Silicone-cord seal, seven M12 IP68 cable glands and a battery bay under the board.</sub>
    </td>
  </tr>
</table>

## 💦 The water circuit

Water enters through a **pressure sensor** and a **flow meter**, then a brass **manifold** splits it into five lines, each closed by its own **latching solenoid valve**.

<p align="center">
  <img src="assets/water_circuit.svg" alt="Water circuit: inlet, pressure sensor, flow meter, 1-to-5 manifold and five latching valves wired to the controller" width="100%">
</p>

## 🏠 In Home Assistant

Once paired through Zigbee2MQTT or ZHA, the five valves become switches and the sensors become entities that you can put on any dashboard, schedule or automation.

<p align="center">
  <img src="assets/ha_dashboard.png" alt="Example Home Assistant irrigation dashboard with water monitoring, quick controls, zone schedules and valve status" width="100%">
</p>

<p align="center"><sub>Illustrative mock-up of an irrigation dashboard. Zones, schedules and values are example data, and the scheduling logic lives in Home Assistant, not in the firmware.</sub></p>

## 🧭 System overview

```mermaid
flowchart LR
    subgraph HOME["🏠 Smart home"]
        HA["Home Assistant<br/>Zigbee2MQTT / ZHA"]
        COORD["Zigbee coordinator"]
        HA <--> COORD
    end

    subgraph BOARD["🟩 WaterDispenser board"]
        MCU["ESP32-C6-MINI-1<br/>Zigbee End Device"]
        BOOST["MT3608 boost<br/>≈ 4.7 V on demand"]
        DRV["3 × DRV8833<br/>H-bridge drivers"]
        BTN["Factory reset<br/>button"]
    end

    subgraph FIELD["💧 Water circuit"]
        V["5 × latching<br/>solenoid valves"]
        PS["Pressure sensor<br/>0.5 – 2.5 V"]
        FS["Flow meter<br/>pulse output"]
    end

    BAT["🔋 Li-ion 1S"]

    COORD <-- "IEEE 802.15.4<br/>Zigbee 3.0" --> MCU
    MCU -- "IN1 / IN2" --> DRV
    MCU -- "nSLEEP = boost enable" --> BOOST
    BOOST -- "VM" --> DRV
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
    class DRV,BOOST drv
    class PS,FS,V sensor
    class HA,COORD,BAT,BTN ext
```

### What your coordinator sees

```mermaid
flowchart TB
    DEV["WaterDispenser<br/>Zigbee End Device"]
    DEV --> EP1["EP 1 · General<br/>Basic + Power Configuration"]
    DEV --> EPV["EP 2 – 6 · Valves 1 – 5<br/>On/Off server"]
    DEV --> EP7["EP 7 · Pressure<br/>Pressure Measurement"]
    DEV --> EP8["EP 8 · Flow<br/>Flow Measurement"]

    EP1 -. "BatteryPercentageRemaining<br/>report 30 s – 600 s" .-> C["Coordinator"]
    EP7 -. "MeasuredValue (10 × kPa)<br/>report 30 s – 600 s" .-> C
    EP8 -. "MeasuredValue (10 × m³/h)<br/>report 30 s – 600 s" .-> C
    C -- "On / Off / Toggle" --> EPV

    classDef ep fill:#ddf4ff,stroke:#0969da,color:#0a3069
    class EP1,EPV,EP7,EP8 ep
```

### Anatomy of a valve command

```mermaid
sequenceDiagram
    autonumber
    actor User
    participant HA as Home Assistant
    participant C as Coordinator
    participant FW as ESP32-C6 firmware
    participant D as Boost + DRV8833
    participant V as Valve

    User->>HA: Turn on "Valve 3"
    HA->>C: On command
    C->>FW: ZCL On/Off · On, endpoint 4
    Note over FW: Stack sets OnOff = ON<br/>and calls the attribute handler
    FW->>FW: Battery ≥ 3.4 V?
    FW->>D: nSLEEP = HIGH (drivers + boost wake up)
    FW->>D: IN1 = HIGH, IN2 = LOW
    D->>V: Open pulse
    Note over FW,V: 50 ms
    FW->>D: IN1 = IN2 = LOW, nSLEEP = LOW (sleep)
    FW-->>C: Default Response (success)
    C-->>HA: Valve 3 = on
    Note over FW: If the pulse fails, OnOff is set<br/>back to the real valve position
```

### Power tree

```mermaid
flowchart LR
    USB["USB-C<br/>5 V VBUS"] --> ESD["USBLC6<br/>ESD protection"] --> LS{"Load sharing<br/>D1 + Q1"}
    BAT["Li-ion 1S<br/>3.0 – 4.2 V"] --> RP["Q2 reverse-polarity<br/>protection"] --> LS
    ESD --> CHG["MCP73831<br/>charger 500 mA"] --> RP
    LS --> VSYS(["VSYS"])
    VSYS --> LDO["AP2112K<br/>3.3 V LDO"] --> V33(["3V3 · ESP32-C6, logic"])
    VSYS --> BOOST["MT3608 boost<br/>≈ 4.7 V, EN = nSLEEP"] --> JP1{"JP1"}
    EXT["VM_EXT ≤ 10.8 V<br/>via PTC fuse F1"] --> JP1
    JP1 --> VM(["VM · DRV8833 / valves"])
    VSYS --> SENS(["Sensor supply"])
```

## 🔩 Hardware at a glance

| | |
| --- | --- |
| **MCU** | ESP32-C6-MINI-1 (RISC-V, 802.15.4 radio), antenna overhanging the board edge |
| **Valve drivers** | 3 × DRV8833 dual H-bridge, shared nSLEEP with a 100 kΩ pull-down |
| **Valve supply** | MT3608 boost, ≈ 4.7 V, enabled only during a pulse; optional external VM up to 10.8 V |
| **Reference valves** | S211 latching solenoid, 4.5 V, 9 Ω coil, 30 ms nominal pulse (the firmware uses 50 ms) |
| **Sensors** | Analog pressure sensor (0.5 – 2.5 V = 0 – 2.5 bar), pulse flow meter (K = 72 pulses/L) |
| **Power** | USB-C, Li-ion 1S (JST PH) with charger, load sharing, ESD and reverse-polarity protection |
| **Connectors** | JST XH 2.5 mm, keyed and crimped, for every valve and sensor |
| **Board** | 60 × 42 mm, 2 layers, 3 mm rounded corners, all parts on the top side |
| **Enclosure** | 93 × 82 × 51 mm printed box (PETG/ASA), IP65 target, room for a 103450 LiPo (≈ 2000 mAh) |

## 🚀 Getting started

### 1 · Build and flash the firmware

You need [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/get-started/) **5.4.1 or newer**. The Zigbee libraries (`esp-zigbee-lib`, `esp-zboss-lib` 1.6.4) are downloaded automatically by the IDF Component Manager.

```bash
git clone https://github.com/MirkoUgoliniDev/WaterDispenser.git
cd WaterDispenser/Firmware
idf.py set-target esp32c6
idf.py build
idf.py -p <PORT> erase-flash      # first flash, or to leave the Zigbee network
idf.py -p <PORT> flash monitor    # Ctrl-] to exit
```

> 💡 **No hardware yet?** Every sensor module has a `DEFAULT_*_SIMULATE_DATA` flag in its header. Turn it on to feed realistic random values and test the whole Zigbee side on a bare ESP32-C6 dev board.

### 2 · Pair it

Enable **permit join** on your coordinator and power the board. The device scans every channel from 11 to 26, joins, and shows up with five switches plus pressure, flow and battery sensors. Hold the reset button (GPIO14) for **3 s** at power-on to clear the network and pair again.

### 3 · Make the board

The routed PCB and the JLCPCB production files (Gerbers, drill, BOM and CPL with LCSC part numbers) are in [`PCB/production/`](PCB/production). Connectors are soldered by hand, everything else can be assembled by JLCPCB. Read the [PCB notes](PCB/README.md) first.

### 4 · Print the enclosure

Ready-to-slice STL and STEP files are in [`Case/out/`](Case/out). The model is parametric: change the dimensions at the top of [`Case/case.py`](Case/case.py) and regenerate. Print and sealing tips are in the [case README](Case/README.md).

## 📁 Repository layout

```
WaterDispenser/
├── Firmware/   # ESP-IDF project: ESP32-C6, Zigbee End Device
├── PCB/        # KiCad 10 project, Freerouting setup, JLCPCB production files
├── Case/       # parametric FreeCAD enclosure, STL/STEP outputs
├── assets/     # images used in this README
└── scripts/    # repository utilities
```

| Folder | Details |
| ------ | ------- |
| [`Firmware/`](Firmware/README.md) | Boot sequence, tasks, Zigbee endpoints, pinout, build and known issues |
| [`PCB/`](PCB/README.md) | Circuit blocks, connectors, 3D models and manufacturing checklist |
| [`Case/`](Case/README.md) | Enclosure design, sealing, cable glands, printing and hardware list |

Each folder also has a `CLAUDE.md` and a `.claude/` directory with the rules, skills and review agents used to develop this project with [Claude Code](https://claude.com/claude-code).

## 🗺️ Status and roadmap

> ⚠️ **Work in progress.** The firmware runs on the ESP32-C6. The rev 0.2 board is routed and has production files, but it has **not been manufactured or tested yet**.

- [x] Firmware: valve pulses, sensors, standard ZCL scales, BDB start-up with retry back-off
- [x] PCB rev 0.2: boost supply, protections, JST XH connectors, full routing, JLCPCB files
- [x] Parametric water-resistant enclosure with collision checks against the board
- [ ] First prototype: assembly, bring-up and strapping-pin checks
- [ ] Read DRV8833 nFAULT, save the valve state, Sleepy End Device for long battery life
- [ ] Zigbee2MQTT external converter and Home Assistant blueprint

The detailed list of open points is in the firmware [known issues](Firmware/README.md#known-issues).

## 🤝 Contributing

Issues and pull requests are welcome! Before opening a pull request:

- build the firmware with `idf.py build` from `Firmware/`;
- define GPIO pins, Zigbee endpoints and the channel mask only in `Firmware/main/include/config.h`, and keep the schematic in `PCB/` aligned with it;
- never commit keys, `build/`, `managed_components/` or `sdkconfig.old`.

Code comments are in English. Some log messages are still in Italian.

## 📜 License

- **Firmware and software** (everything outside `PCB/`): [MIT License](LICENSE).
- **Hardware design** (`PCB/`): [CERN Open Hardware Licence v2 – Strongly Reciprocal](PCB/LICENSE) (CERN-OHL-S-2.0).

Third-party components keep their own licenses: ESP-IDF (Apache-2.0) and the Espressif Zigbee SDK libraries, which the Component Manager downloads at build time under their own terms.

## ⚠️ Disclaimer

This project controls water. A software or hardware fault can leave a valve open and **cause flooding**. Use it at your own risk, add a mechanical shut-off, and test it carefully before leaving it unattended. The software and hardware are provided "as is", without warranty of any kind (see the licenses).

<div align="center">
<sub>Made with ☕, solder and a lot of Zigbee packets by <a href="https://github.com/MirkoUgoliniDev">Mirko Ugolini</a>.</sub>
</div>
