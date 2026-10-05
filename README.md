# Sailowtech-CTD

Open-source oceanographic CTD (Conductivity, Temperature, Depth) probe firmware, developed within the Sailowtech association.

Target: **nRF52840** · **Zephyr RTOS / nRF Connect SDK** · C/C++ · Apache 2.0

---

## Table of contents

1. [Overview](#overview)
2. [Hardware](#hardware)
3. [Repository layout](#repository-layout)
4. [Firmware architecture](#firmware-architecture)
5. [Getting started](#getting-started)
6. [Configuration](#configuration)
   - [`prj.conf` (Kconfig)](#prjconf-kconfig)
   - [Devicetree overlay](#devicetree-overlay)
   - [`sensor_profile.h`](#sensor_profileh)
7. [Adding a sensor](#adding-a-sensor)
8. [Operating modes](#operating-modes)
9. [Troubleshooting](#troubleshooting)
10. [License](#license)

---

## Overview

Sailowtech-CTD measures salinity, temperature and depth for marine scientific use. The probe is deployed from a boat and retrieved regularly at the surface, where data is offloaded over BLE.

Main features:

- Non-blocking RTOS task architecture
- Per-sensor state machines (no blocking delays)
- Active power management (sensor power-gating)
- Sensors described in devicetree: adding a sensor mostly means editing the overlay and one profile entry

## Hardware

| Part | Description |
|------|-------------|
| MCU | nRF52840 SoC |
| Sensors | Conductivity, temperature, pressure/depth (see your overlay for the exact list) |
| Power gating | MOSFET / load switch per sensor, driven by a GPIO |
| Connectivity | BLE |

## Repository layout

> Adapt the names below to your tree if they differ.

```
.
├── CMakeLists.txt
├── prj.conf                      # Kconfig options
├── boards/
│   └── <board>.overlay           # Devicetree overlay (pins, buses, sensors)
├── include/
│   └── sensor_profile.h          # Sensor list + sampling/power profiles
└── src/
    ├── main.c
    ├── acquire.c                 # Acquire task
    ├── store.c                   # Store task
    ├── power.c                   # Power task
    └── network.c                 # Network task (BLE)
```

## Firmware architecture

Four Zephyr threads (tasks):

| Task | Role |
|------|------|
| **Acquire** | Non-blocking, per-sensor state machines driven by timestamps (no `k_sleep` inside a measurement) |
| **Store** | Local data persistence |
| **Power** | Powers sensors on/off through load switches; handles monitoring ↔ profiling mode switch |
| **Network** | BLE connectivity |

Data flow: `Power` enables a sensor → `Acquire` runs its state machine and produces samples → `Store` persists them → `Network` exposes them over BLE.

## Getting started

### Prerequisites

- [nRF Connect SDK](https://docs.nordicsemi.com/bundle/ncs-latest/page/nrf/installation.html) (includes Zephyr and `west`)
- A J-Link / nRF52840 DK debugger for flashing

### Build

```bash
west build -b <board> -p auto
```

Replace `<board>` with your target (e.g. `nrf52840dk/nrf52840` or your custom board name).

Zephyr automatically picks up `boards/<board>.overlay` and `prj.conf` from the app folder. To use an extra overlay or config fragment:

```bash
west build -b <board> -- -DEXTRA_DTC_OVERLAY_FILE=my_extra.overlay -DEXTRA_CONF_FILE=my_extra.conf
```

### Flash and monitor

```bash
west flash
```

Logs are available through RTT or UART depending on `prj.conf` (see below):

```bash
# RTT
JLinkRTTViewer
# or UART
screen /dev/ttyACM0 115200
```

## Configuration

Three files control the firmware. Rule of thumb:

| File | Answers the question |
|------|----------------------|
| `boards/<board>.overlay` | *What hardware is wired where?* (pins, buses, sensors, power switches) |
| `prj.conf` | *Which software features are enabled?* (drivers, BLE, logging, stack sizes) |
| `include/sensor_profile.h` | *How are the sensors used?* (which sensors, sampling rates, power timing, per mode) |

### `prj.conf` (Kconfig)

`prj.conf` enables Zephyr subsystems and drivers. Typical content:

```ini
# Sensors / buses
CONFIG_I2C=y
CONFIG_SPI=y
CONFIG_ADC=y
CONFIG_SENSOR=y
CONFIG_GPIO=y

# Power gating (regulator-fixed nodes)
CONFIG_REGULATOR=y

# Storage
CONFIG_FLASH=y
CONFIG_NVS=y

# BLE
CONFIG_BT=y
CONFIG_BT_PERIPHERAL=y
CONFIG_BT_DEVICE_NAME="Sailowtech-CTD"

# Logging
CONFIG_LOG=y
CONFIG_USE_SEGGER_RTT=y
CONFIG_LOG_BACKEND_RTT=y

# Low power
CONFIG_PM_DEVICE=y
```

When you add a sensor, you usually need to enable its **driver** here (e.g. `CONFIG_<DRIVER>=y`) and the **bus** it uses if not already enabled. If the build fails with a missing symbol or the device is `NOT ready` at runtime, check this file first.

To find the right option: `west build -t menuconfig` and search with `/`.

### Devicetree overlay

The overlay (`boards/<board>.overlay`) describes the hardware. It extends the board's base devicetree without modifying it.

#### 1. Enable a bus

```dts
&i2c0 {
    status = "okay";
    clock-frequency = <I2C_BITRATE_FAST>;
};
```

#### 2. Declare a sensor on that bus

```dts
&i2c0 {
    temp_sensor: temp@48 {
        compatible = "vendor,device";   /* must match a Zephyr driver binding */
        reg = <0x48>;                   /* I2C address */
        status = "okay";
    };
};
```

- `temp_sensor:` is the **node label**. This is the name used in C code (`DT_NODELABEL(temp_sensor)`).
- `compatible` selects the driver. It must exist in Zephyr's bindings (`dts/bindings/`) or in your own `dts/bindings/` folder.
- `reg` is the I2C address (for SPI, it is the chip-select index).

#### 3. Declare a power switch for the sensor

Each sensor is power-gated through a GPIO-driven MOSFET / load switch. Describe it as a fixed regulator:

```dts
/ {
    temp_sensor_pwr: temp-sensor-pwr {
        compatible = "regulator-fixed";
        regulator-name = "temp_sensor_pwr";
        enable-gpios = <&gpio0 13 GPIO_ACTIVE_HIGH>;
        startup-delay-us = <5000>;      /* time the sensor needs after power-up */
    };
};
```

The `Power` task enables/disables this node with the Zephyr regulator API (`regulator_enable()` / `regulator_disable()`).

#### 4. Analog sensors (ADC)

For an analog front-end (e.g. conductivity), declare the ADC channel:

```dts
&adc {
    status = "okay";
    #address-cells = <1>;
    #size-cells = <0>;

    channel@0 {
        reg = <0>;
        zephyr,gain = "ADC_GAIN_1_6";
        zephyr,reference = "ADC_REF_INTERNAL";
        zephyr,acquisition-time = <ADC_ACQ_TIME_DEFAULT>;
        zephyr,input-positive = <NRF_SAADC_AIN0>;
        zephyr,resolution = <12>;
    };
};
```

### `sensor_profile.h`

`sensor_profile.h` is the single place where the application decides **which sensors exist and how they behave**. It links the devicetree nodes (hardware) to the `Acquire` and `Power` tasks (software).

> The struct and field names below describe the intended structure. Keep them aligned with the actual definitions in `include/sensor_profile.h`.

Each sensor entry contains:

| Field | Meaning |
|-------|---------|
| `dev` | Pointer to the Zephyr device (from the devicetree node label) |
| `pwr` | Pointer to the power-switch regulator device |
| `warmup_ms` | Time between power-on and the first valid measurement |
| `conversion_ms` | Time the sensor needs to complete one measurement |
| `period_ms` (per mode) | Sampling period in monitoring / profiling mode |
| `channel` | Zephyr `sensor_channel` to read (e.g. `SENSOR_CHAN_AMBIENT_TEMP`) |

Example:

```c
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>

static const struct sensor_profile SENSORS[] = {
    {
        .name          = "temperature",
        .dev           = DEVICE_DT_GET(DT_NODELABEL(temp_sensor)),
        .pwr           = DEVICE_DT_GET(DT_NODELABEL(temp_sensor_pwr)),
        .channel       = SENSOR_CHAN_AMBIENT_TEMP,
        .warmup_ms     = 10,
        .conversion_ms = 20,
        .period_ms     = { [MODE_MONITORING] = 60000,
                           [MODE_PROFILING]  = 100 },
    },
    /* one entry per sensor */
};
```

The `Acquire` task iterates over this array: for each sensor it runs a state machine (`IDLE → POWER_UP → WARMUP → CONVERT → READ → POWER_DOWN`) using timestamps compared to `warmup_ms`, `conversion_ms` and `period_ms`. Nothing blocks, so all sensors progress in parallel.

## Adding a sensor

Checklist, in order:

1. **Wire it.** Pick the bus (I2C / SPI / ADC) and a free GPIO for the power switch.
2. **Overlay: bus.** Make sure the bus node is `status = "okay"` in `boards/<board>.overlay`.
3. **Overlay: sensor node.** Add the node under the bus with a unique **node label**, the `compatible` string of its driver and its `reg` address.
4. **Overlay: power switch.** Add a `regulator-fixed` node with the enable GPIO and a `startup-delay-us`.
5. **`prj.conf`.** Enable the sensor driver (`CONFIG_<DRIVER>=y`) and any missing bus option.
6. **`sensor_profile.h`.** Add a new entry in `SENSORS[]` using your two node labels (`dev`, `pwr`), the channel to read, the warm-up / conversion times from the datasheet, and the period for each mode.
7. **Build and flash**, then check the logs: the sensor must be reported as `ready` and values must appear in the output.

```bash
west build -b <board> -p auto && west flash
```

### If there is no Zephyr driver for the sensor

Two options:

- Write a minimal driver (devicetree binding in `dts/bindings/` + driver in `drivers/sensor/`) so it works like any other sensor.
- Or declare the bare bus device in the overlay (e.g. `&i2c0`) and read the sensor with `i2c_write_read()` in a custom read function referenced from its `sensor_profile.h` entry.

## Operating modes

The `Power` task switches between two modes. Sampling periods and which sensors run are defined per mode in `sensor_profile.h`.

| Mode | When | Behaviour |
|------|------|-----------|
| **Monitoring** | Probe at the surface / idle | Low sampling rate, sensors powered off between measurements, BLE available |
| **Profiling** | Probe in the water, descending / ascending | High sampling rate, sensors kept powered, data stored locally |

## Troubleshooting

| Symptom | Likely cause |
|---------|--------------|
| `device is not ready` | Driver not enabled in `prj.conf`, bus `status` not `"okay"`, or sensor not powered when initialised |
| Build error: `undeclared __device_dts_ord_X` | Node label misspelled, or node has `status = "disabled"` |
| Sensor returns garbage / zeros | `warmup_ms` or `conversion_ms` too short in `sensor_profile.h`, or wrong I2C address in `reg` |
| Overlay changes not applied | Run a pristine build: `west build -p always` |
| Flash/RAM overflow | Reduce `CONFIG_LOG` verbosity, thread stack sizes or disable unused drivers in `prj.conf` |

Useful commands:

```bash
west build -t menuconfig        # browse Kconfig options
west build -t guiconfig         # same, graphical
# Final devicetree after overlay merge:
less build/zephyr/zephyr.dts
```

## License

Apache 2.0
