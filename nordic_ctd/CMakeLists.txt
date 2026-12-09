cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(nordic_ctd)

target_sources(app PRIVATE src/main.c 
src/protocols/ble.c
src/protocols/calibration.c

src/acquisition.c

src/protocols/sensor_bus.c
src/protocols/sc16is752.c

src/storage/ctd_storage.c

src/sensors/rinko_ft.c
src/sensors/ezo.c
src/sensors/ezo_uart.c
src/sensors/trilux.c

)
