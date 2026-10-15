cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(nordic_ctd)

target_sources(app PRIVATE src/main.c 
src/ble.c
src/sensors/conversion.c 

src/acquisition.c

src/protocols/protocol.c
src/protocols/checksum.c
src/protocols/ctd_uart.c
src/protocols/i2c.c

src/storage/ctd_storage.c

src/sensors/rinko_ft.c
src/sensors/ezo.c
src/sensors/sensors.c
)
