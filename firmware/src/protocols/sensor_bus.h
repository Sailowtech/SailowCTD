#ifndef SENSOR_BUS_H
#define SENSOR_BUS_H

/*
 * Bus access (UART + I2C) to the sensors, independent of what they send.
 * Replaces protocol.c/h, ctd_uart.c/h and i2c.c/h.
 * Port and baud rate: sensor profile (.bus, .baud).
 * Pins: board devicetree (aliases sensor-rs232, sensor-i2c,
 * sensor-uart-bridge = SC16IS752 for UART_A / UART_B).
 */

#include <zephyr/kernel.h>
#include <stddef.h>
#include "../sensors/sensor_profile.h"
#include "report.h"

/* Initialises the ports used by sensors[] (RS232 by IRQ, UART_A/B by
 * polling the SC16IS752) and checks the I2C bus. 0 on success, error < 0
 * otherwise (the ports that work remain usable). */
int sensor_bus_init(void);

/*
 * Queries sensor p with p->acq_cmd, on the bus of its profile.
 * resp receives the raw reply (UART: without eol; I2C: without the status byte).
 * 0 on success, -ETIMEDOUT, -EMSGSIZE, -EIO, -ENODATA or the bus error.
 */
int sensor_bus_query(const struct sensor_profile *p, char *resp, size_t size,
                     k_timeout_t timeout);

/* Like sensor_bus_query(), but with any command (calibration...).
 * UART: the checksum is added by the profile (build_request), if it has one. */
int sensor_bus_command(const struct sensor_profile *p, const char *cmd, char *resp,
                       size_t size, k_timeout_t timeout);

/* --- Raw access ("tx" command in main.c), no checksum, no conversion --- */

/* I2C: writes cmd, waits p->i2c_wait_ms, reads the ASCII reply (same error codes). */
int sensor_bus_i2c_query(const struct sensor_profile *p, const char *cmd,
                         char *resp, size_t size, k_timeout_t timeout);

/* UART (p's port): flushes the receiver, then sends txt + eol as is. */
int sensor_bus_uart_send_raw(const struct sensor_profile *p, const char *txt,
                             const char *eol);

/* UART (p's port): one received byte. 0 on success, -ETIMEDOUT otherwise. */
int sensor_bus_uart_get_byte(const struct sensor_profile *p, uint8_t *b,
                             k_timeout_t timeout);

/* Prints the state of the I2C bus, the SC16IS752, each serial port and the
 * sensors connected to them ("status" command). probe = true: queries each
 * sensor first (avoid during an acquisition). */
void sensor_bus_print_status(report_out_t out, bool probe);

/* Presence of sensors[idx] in one word: "OK", "absent", "unknown" or
 * "ERROR n" (written into buf). Based on its last request. */
const char *sensor_bus_presence_str(int idx, char *buf, size_t size);

/* 0 if sensor sensors[idx] can be used, -EADDRINUSE if its channel
 * (serial port or I2C address) is already taken by a sensor listed before it
 * in sensors[]. Valid after sensor_bus_init(). */
int sensor_bus_check(int idx);

/* Result of the last request to sensor sensors[idx] (acquisition,
 * calibration or sensor_bus_probe): 0 = it answered, 1 = never queried,
 * < 0 = error (-ETIMEDOUT: no reply on a serial port; -EIO: no ACK on the
 * I2C bus, usually a missing sensor). */
int sensor_bus_presence(int idx);

/* Sends a measurement request to sensors[idx] to see whether it is connected.
 * Updates sensor_bus_presence(). Blocks for up to acq_timeout_ms. */
int sensor_bus_probe(int idx);

/* Channel name ("RS232", "UART_A", "I2C"...). */
const char *sensor_bus_name(enum sensor_bus bus);

/* 0 if the channel is ready, otherwise its initialisation error. */
int sensor_bus_state(enum sensor_bus bus);

#endif /* SENSOR_BUS_H */
