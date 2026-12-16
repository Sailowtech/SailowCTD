cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(nordic_ctd)

target_sources(app PRIVATE
    src/main.c
    src/protocols/acquisition.c
    src/protocols/report.c
    src/protocols/rtc_clock.c
    src/protocols/metadata.c

    src/protocols/ble.c
    src/protocols/calibration.c
    src/protocols/sensor_bus.c
    src/protocols/sc16is752.c

    src/storage/ctd_storage.c
)

# Sensors: every file in src/sensors/ is built, so a new sensor needs
# nothing added here (CONFIGURE_DEPENDS: CMake reruns by itself when a file
# is added or removed there). Those not listed in sensors[]
# (sensor_profile.h) only take up a little flash.
file(GLOB SENSOR_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/sensors/*.c)
target_sources(app PRIVATE ${SENSOR_SOURCES})
