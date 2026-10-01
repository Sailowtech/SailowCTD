cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(nordic_ctd)

target_sources(app PRIVATE src/main.c src/ctd_uart.c src/conversion.c)
