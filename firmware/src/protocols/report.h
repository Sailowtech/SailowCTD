#ifndef REPORT_H
#define REPORT_H

/*
 * Status texts shared by the USB console and Bluetooth.
 * Each function writes through "out": printk for the console, or the BLE
 * send function (ble.c), which splits the text into NUS notifications.
 */

typedef void (*report_out_t)(const char *fmt, ...);

/* "status": SD card, buses, serial ports and connected sensors.
 * When no acquisition is running, queries each sensor first. */
void report_status(report_out_t out);

/* "sensors": one sheet per sensor ("key: value" format, parsed by
 * ctd_interface.html). When no acquisition is running, also checks that
 * each sensor is present. */
void report_sensors(report_out_t out);

#endif /* REPORT_H */
