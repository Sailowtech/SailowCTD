# Sailowtech-CTD

Open-source oceanographic CTD (Conductivity, Temperature, Depth) probe firmware, developed within the Sailowtech association.

## Overview

Sailowtech-CTD measures salinity, temperature, and depth for marine scientific use. The probe is deployed from a boat and retrieved frequently at the surface, which drives several of the architecture choices below.

This repository is a full firmware rewrite: migrating from the original Raspberry Pi + Python implementation to an embedded MCU platform running C/C++ on an RTOS.

The project sits between accessible-but-basic designs (e.g. OpenCTD) and proprietary research instruments, with:

- Non-blocking RTOS task architecture
- Active power management
- A structured backend/frontend stack



## Hardware

MCU	nRF52840 SoC

## Firmware architecture

Built on Zephyr RTOS / nRF Connect SDK, structured as four FreeRTOS/Zephyr tasks:

- **Acquire** — non-blocking, per-sensor state machines driven by timestamps rather than blocking delays
- **Store** — local data persistence
- **Power** — sensor power-gating via MOSFET/load-switch control; drives the monitoring/profiling mode switch
- **Network** — connectivity (BLE)

### Why nRF52840 + Zephyr

The platform choice moved from an initial STM32 + FreeRTOS candidate to nRF52840 + Zephyr for native BLE, an STM32-class low-power sleep floor, fully open-source licensing (Apache 2.0), and modular sensor support via device tree overlays. BLE is sufficient given the boat-deployed, surface-retrieved usage pattern; LoRa was ruled out as unnecessary complexity.









## License

Apache 2.0
