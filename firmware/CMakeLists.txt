cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(nordic_ctd)

target_sources(app PRIVATE
    src/main.c
    src/protocols/acquisition.c
    src/protocols/report.c

    src/protocols/ble.c
    src/protocols/calibration.c
    src/protocols/sensor_bus.c
    src/protocols/sc16is752.c

    src/storage/ctd_storage.c
)

# Capteurs : tous les fichiers de src/sensors/ sont compilés, un nouveau
# capteur n'a rien à ajouter ici (CONFIGURE_DEPENDS : relance CMake tout seul
# quand un fichier y est ajouté ou retiré). Ceux qui ne sont pas dans
# sensors[] (sensor_profile.h) ne font que prendre un peu de flash.
file(GLOB SENSOR_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/sensors/*.c)
target_sources(app PRIVATE ${SENSOR_SOURCES})
