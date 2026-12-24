# Sailowtech CTD — PCB design & firmware rewrite

[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25426396.svg)](https://doi.org/10.5281/zenodo.25426396)

A modular, low-tech CTD probe built around a custom nRF52840 board. It replaces the
previous Raspberry Pi + Python version with a microcontroller running Zephyr: it boots
instantly, logs every measurement to a microSD card, and is driven from a web page over
USB (or over Bluetooth).

Project carried out with the SENSE lab (EPFL) and the Sailowtech association.

## Repository layout

| Path | Contents |
|---|---|
| `hardware/` | KiCad project of the PCB (schematic, layout, Gerbers, BOM, placement files) |
| `firmware/` | Zephyr application for the board (nRF Connect SDK v3.4.0) |
| `ctd_interface.html` | Web interface (Web Serial): calibration, acquisition, live data, SD readback |
| `docs/` | Block diagram, MCU comparison, board pictures and project documents |

## Hardware

| Part | Role |
|---|---|
| Insight SiP ISP1807 (nRF52840) | MCU with Bluetooth LE and on-module antenna |
| 2 × TPS629210 | 5 V and 3.3 V buck converters from the 12 V battery |
| MAX3232 | RS-232 port for professional sensors (e.g. JFE RINKO FT) |
| SC16IS752 + 1.8432 MHz crystal | Two extra UARTs over I2C, with exact baud rates |
| microSD socket (SPI) | Data storage |
| DS3231 header | Real-time clock (Adafruit module, CR1220 coin cell): dates the measurements |
| USB-C, JST GH connectors, SWD header | Console / web interface, locking sensor connectors, programming |

Datasheets (from the manufacturers, not copied into this repository):

- [ISP1807 module (Insight SiP)](https://www.insightsip.com/fichiers_insightsip/pdf/ble/ISP1807/isp_ble_DS1807.pdf)
- [TPS629210 buck converter (TI)](https://www.ti.com/lit/ds/symlink/tps629210.pdf)
- [MAX3232 Breakout](https://www.mouser.ch/datasheet/3/888/1/ICB_MAX3232.pdf)
- [MAX3232 RS-232 transceiver (TI)](https://www.ti.com/lit/ds/symlink/max3232.pdf)
- [SC16IS752 / SC16IS762 dual UART bridge (NXP)](https://www.nxp.com/docs/en/data-sheet/SC16IS752_SC16IS762.pdf)
- [DS3231 precision RTC breakout (Adafruit)](https://learn.adafruit.com/adafruit-ds3231-precision-rtc-breakout)

Sensor ports on the board:

| Bus | Connector | Notes |
|---|---|---|
| `RS232` | `RS232_OUTPUT1` | nRF UART → MAX3232 |
| `UART_A` | `CONN_UART1` (TXA/RXA) | SC16IS752 channel A, 3.3 V levels |
| `UART_B` | `CONN_UART1` (TXB/RXB) | SC16IS752 channel B, 3.3 V levels |
| `GPIO_UART` | `CONN_GPIO1` (GPIO_1 = TX, GPIO_2 = RX) | native UART, 3.3 V, defined in `boards/ctd.overlay` |
| `I2C` | `CONN_SC16IS752` (SCL, SDA, 3.3 V, GND) | shared bus, 100 kHz |

## Firmware

### Architecture

```
sensors ──► bus (RS-232 / UART A-B / GPIO UART / I2C) ──► one acquisition thread per sensor
                                                              │
                                                              ▼
                                                     measurement queue ──► storage thread ──► microSD
                                                              │
                                                              └──► console (USB) and Bluetooth (NUS)
```

- `src/main.c` — console and commands
- `src/protocols/acquisition.c` — one thread per sensor, created automatically from the sensor table
- `src/protocols/report.c` — `status` and `sensors` texts, shared by the USB console and Bluetooth
- `src/protocols/metadata.c` — position and note of the next acquisition (`pos`, `note`)
- `src/sensors/` — one file per sensor (`rinko_ft.c`, `ezo_ec.c`, `ezo_rtd.c`, `ezo_do.c`, `bar30.c`, `trilux.c`) and `sensor_profile.h`
- `src/protocols/` — sensor buses, SC16IS752 driver, guided calibration, Bluetooth
- `src/storage/` — binary log on the microSD card

### Adding or changing a sensor

Everything specific to a sensor lives in its *profile* (bus, baud rate or I2C address,
request command, period, timeout, usual reply time, parser, measured quantities and units,
calibration steps).

The **reply time** (`reply_ms`) is the usual time from the request to the complete reply. Fill it
in from the `reply_ms` of the `stats` line after an acquisition (0 = not measured yet). It is
only used to warn when a period is too short. The **timeout** must stay above it (about 1.5 to 2×):
it is how long to wait before giving up on a reply, not a property of the period.

1. Create `src/sensors/<sensor>.c` with its `struct sensor_profile` (copy an existing one).
   New files in `src/sensors/` are picked up by CMake automatically.
2. Add it at the **end** of the `sensors[]` table in `src/sensors/sensor_profile.h`.

The EZO circuits work over UART or I2C: change the `BUS` line just above the profile, at the end of their file
(and put the circuit itself in the same mode).

That is all: the number of sensors, the threads and the stacks follow from the table.
Two sensors on the same serial port, or with the same I2C address, are detected at boot;
the later one is ignored and reported by `status` and `sensors`.

Currently configured:

| # | Sensor | Bus | Quantities |
|---|---|---|---|
| 0 | JFE RINKO FT | RS-232, 38400 baud | temperature (°C), dissolved oxygen (µmol/L) |
| 1 | Atlas Scientific EZO-EC | GPIO UART (GPIO_1 TX / GPIO_2 RX), 9600 baud | conductivity (µS/cm), TDS (ppm), salinity (PSU), specific gravity |

### Building and flashing

Requirements: nRF Connect SDK **v3.4.0** and its toolchain, and a J-Link (SWD) probe.

**VS Code (nRF Connect extension):** add `firmware/` as an application and create a build
configuration with board `ctd` and the CMake argument `-DBOARD_ROOT=<path to>/firmware`.

**Command line** (from an nRF Connect toolchain shell):

```sh
west build -b ctd -d firmware/build_ctd -s firmware -- -DBOARD_ROOT=$(pwd)/firmware
west flash -d firmware/build_ctd
```

After moving the `firmware/` folder, delete `build_ctd/` and build again (the CMake cache
keeps absolute paths).

### Console commands

Over the USB-C port (USB CDC ACM, any baud rate):

| Command | Action |
|---|---|
| `start [s]` | start an acquisition of `s` seconds (default 10, max 86400) |
| `stop` | stop the running acquisition |
| `read` | print the records stored on the SD card |
| `reset` | erase the stored records |
| `cal` | guided calibration |
| `status` | SD card and sensor bus status |
| `sensors` | connected sensors: quantities, units, sampling rate, bus |
| `period [n ms]` | list the measurement periods, or set sensor `n`'s period in ms (`0` = profile default); kept until reboot, refused during an acquisition |
| `time [date]` | print the clock (UTC), or set it: `time 2026-12-15 14:03:22` (UTC) or `time <unix seconds>` |
| `pos [lat lon]` | position of the next acquisition in decimal degrees (north and east > 0): `pos 46.5191 6.6323`; `pos clear` removes it |
| `note [text]` | note of the next acquisition, 64 bytes max (UTF-8: an accented letter counts 2); `note clear` removes it |
| `tx <n> <text>` | send raw text to sensor `n` |
| `help` | list the commands |

Over Bluetooth LE the probe advertises as **`CTD`** with the Nordic UART Service and accepts
`start [s]`, `stop`, `read`, `reset`, `status`, `sensors`, `period`, `time`, `pos`, `note` and `help`. Answers use the same
text as the USB console, and during an acquisition the live values and start/end messages are
also sent over Bluetooth. One command per write; commands are queued and run in order.
Calibration and `tx` are USB only.

At the end of every acquisition the probe prints a report, one line per sensor and one for the
storage, for example:

```
stats EZO-EC: requests=600 ok=600 timeouts=0 errors=0 late=0 reply_ms=598/603/641 period_ms=1000
stats clock: start=2026-12-15T14:03:22Z end=2026-12-15T14:13:22Z uptime_drift_ms=-12
stats storage: writes=2400 errors=0 write_ms_max=38 queue_peak=6/128 lost=0
```

- `late`: time slots skipped because a request lasted longer than the period (the schedule
  keeps its grid instead of firing the next requests back to back);
- `reply_ms`: time from the request to the complete reply, min/avg/max over valid replies.
  If it is longer than the period, the sensor only measures every
  `(reply / period + 1) × period` ms. `period` warns about it (`! warning: ...`), using the
  last measured reply time, or the profile's `reply_ms` before any acquisition. `sensors` shows it
  as `reply_ms: 458 (measured)` or `reply_ms: 460 (profile)`;
- `write_ms_max`: slowest SD card write; `queue_peak`: most values waiting to be written;
  `lost`: values dropped because the queue was full;
- `uptime_drift_ms`: how much the board's own timer (32 kHz crystal) counted more (> 0) or less
  than the DS3231 over the acquisition. Only printed when the clock is set.

### Data format

Measurements are appended to `CTD.BIN` on the microSD card (FAT). Each record is 16 bytes:

| Field | Type | Content |
|---|---|---|
| `magic` | `uint16` | `0x4354` ("CT") |
| `id` | `uint16` | `(quantity << 8) \| sensor index` |
| `t_ms` | `uint32` | acquisition time, ms since boot |
| `value` | `int32` | value in milli-units |
| `crc` | `uint32` | CRC32 of the four fields above |

**Real time.** The DS3231 clock keeps UTC on its CR1220 coin cell. Set it once from the web
page (*Set clock to this computer's time*) or with `time`. At the start and the end of every
acquisition, if the clock is set, the probe waits for the clock's next second tick and appends
a **time record**: `id = 0xFFFF`, `t_ms` = the board's uptime at that tick, `value` = that
second in Unix time (UTC, read as `uint32`). A measurement's real time is then
`value + (t_ms_measurement - t_ms_time_record) / 1000`, using the last time record before it
from the same power-up (the uptime restarts at every power-up). `read` prints them as
`N: time t=... ms unix=...`. Without a set clock, no time record is written and the
measurements keep their time since power-up only.

**Acquisition metadata.** Right after its time record, every acquisition writes a few more
records, all with the same `t_ms`:

| `id` | `value` | `read` prints |
|---|---|---|
| `0xFFFB` start | planned duration in s; written by every acquisition, marks its start | `N: start t=... ms duration=...` |
| `0xFFFE` latitude | degrees × 10⁷ (`46.5191` → `465191000`), only after `pos` | `N: lat t=... ms value=...` |
| `0xFFFD` longitude | degrees × 10⁷, only after `pos` | `N: lon t=... ms value=...` |
| `0xFFFC` note | 4 bytes of the UTF-8 note in text order, repeated as needed, the last one padded with 0; only after `note` | `N: note t=... ms hex=...` |

The position and note are written at the next `start` only, then cleared on the probe, so they
never end up on a later acquisition by mistake. Every measurement after a start record (same
power-up) belongs to that acquisition. IDs `0xFF00`–`0xFFFF` are reserved.

The web interface can read the records back and export them as CSV, with the real time of each
measurement in UTC and in the computer's time zone (`utc_time`, `local_time`), and the
acquisition each one belongs to with its position and note (`acquisition`, `latitude`,
`longitude`, `note`).

## Web interface

Open `ctd_interface.html` in Chrome or Edge and either plug the probe in with USB-C and click
*Connect (USB)* (Web Serial), or click *Bluetooth* and pick `CTD` (Web Bluetooth; also works
in Chrome on Android, not on iOS). Nothing to install. Over Bluetooth, guided calibration and
raw commands are disabled. The page has two tabs:

- **Dashboard**
  - board status (SD card, clock, sensor buses), the probe clock compared with the computer's,
    and a button to set the clock to the computer's time
  - acquisition: choose a duration, start / stop, follow the progress, see live values,
    and the end-of-acquisition report
  - optional position and note for the acquisition, sent with Start. *My position* takes the
    position of the phone or computer from the browser. This needs location to be allowed in the
    browser **and** in the operating system (Windows: *Settings → Privacy & security → Location*,
    including *Let desktop apps access your location*). A computer without GPS locates itself from
    nearby Wi-Fi networks, and the page shows the accuracy.
  - guided calibration: the probe leads each step, answers are given with buttons
  - stored measurements: read back the SD card, see the list of acquisitions (start, duration,
    position with a map link, note), and download everything as CSV
- **Sensors** — one card per connected sensor: bus, baud rate, sampling rate,
  request, reply time (measured or from the profile), timeout, measured quantities and last value;
  the measurement period can be changed there, with a warning when it is shorter than the reply
  time

## Status and known limitations

- **Time:** measurements carry the board's uptime in ms; their real time comes from the
  DS3231 time records written at the start and end of each acquisition (see *Data format*).
  The DS3231's square-wave output (SQW) is not used.
- **RS-232:** the MAX3232 stage needs a rework on the current PCB; the RINKO FT is not validated yet.
- **Metadata:** the position is that of the phone or computer when Start is clicked (fine for a
  vertical profile, not for a towed probe: the probe has no GPS of its own). The probe ID, the
  operator and the sensors' serial numbers and calibration dates are not recorded yet.
- **Phase 2:** connected mode with the Sailowtech weather station and validation against a reference CTD.

## License and citation

### License

This project uses **three licences, one for each part**. This is not a choice between
licences: each part is covered only by its own licence (you cannot, for example, pick the
MIT licence for the hardware).

- Firmware, web interface and other software: [MIT](LICENSE-MIT)
- Hardware design files in `hardware/` (schematics, PCB layouts, Gerbers):
  [CERN-OHL-S-2.0](LICENSE-CERN-OHL-S) (CERN Open Hardware Licence v2, strongly reciprocal;
  same text as [hardware/LICENSE](hardware/LICENSE)). If you modify and distribute the boards,
  or make products from them, you must publish your modified design under the same licence.
- Documentation in `docs/` (project report, figures, photos, diagrams):
  [CC-BY-4.0](LICENSE-CC-BY) (Creative Commons Attribution 4.0). You may reuse and adapt it,
  including commercially, as long as you credit the authors, link to the licence and say
  what you changed.

Third-party KiCad symbols and footprints in `hardware/*/Librairy/` come from Ultra Librarian
and remain under their provider's terms.

### How to cite

If you use this probe, its firmware or its hardware design in your work, please cite it.
The project is archived on Zenodo, which gives it a permanent DOI:

[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25426396.svg)](https://doi.org/10.5281/zenodo.25426396)

> Romand, T., & Peseux, M. (2026). *SailowCTD: an open, low-cost CTD probe*. Sailowtech,
> SENSE Lab (EPFL). Zenodo. https://doi.org/10.5281/zenodo.25426396

```bibtex
@software{sailowctd,
  author    = {Romand, Tom and Peseux, Max},
  title     = {{SailowCTD: an open, low-cost CTD probe}},
  year      = {2026},
  publisher = {Zenodo},
  doi       = {10.5281/zenodo.25426396},
  url       = {https://doi.org/10.5281/zenodo.25426396}
}
```

- The DOI above, **10.5281/zenodo.25426396**, covers all versions and always resolves to the
  latest one. To cite the exact version you used, take the DOI of that version from the
  [Zenodo page](https://doi.org/10.5281/zenodo.25426396) (v1.0: 10.5281/zenodo.25426397).
- GitHub's **"Cite this repository"** button, in the right-hand column of the repository
  page, gives the same reference in APA or BibTeX, from [CITATION.cff](CITATION.cff).
- The licences do not require a citation in a publication (the CC-BY licence of the
  documentation only requires crediting the authors when you reuse it), but citing the
  project helps it and the Sailowtech association to be known and to keep going.
