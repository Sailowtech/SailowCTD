#ifndef ACQUISITION_H
#define ACQUISITION_H

#include <stdbool.h>
#include <stdint.h>

#define ACQ_DEFAULT_S  10       /* acquisition length when none is given */
#define ACQ_MAX_S      86400    /* 24 h */

/* Starts the acquisition and storage threads. */
void acquisition_start(void);

/*
 * Starts a duration_s-second acquisition on every sensor
 * (0 = ACQ_DEFAULT_S). 0 on success, -EBUSY if an acquisition is already
 * running, -EAGAIN if the sensors are reserved (calibration, tx),
 * -EINVAL if the duration exceeds ACQ_MAX_S.
 */
int acquisition_trigger(uint32_t duration_s);

/* Text command "start [seconds]" (arg = what follows "start").
 * Prints the result on the console and returns acquisition_trigger()'s result. */
int acquisition_command(const char *arg);

/* Stops the running acquisition (no effect if there is none). */
void acquisition_stop(void);

/* true while at least one sensor is acquiring (or while the sensors are
 * reserved by acquisition_reserve()). */
bool acquisition_running(void);

/* Reserves the sensors for direct access (calibration, tx command):
 * false if an acquisition is running. While the reservation holds,
 * "start" returns -EAGAIN. Release with acquisition_release(). */
bool acquisition_reserve(void);
void acquisition_release(void);

/* Measurement period of sensors[idx], in ms. Starts at the profile's
 * acq_period_ms and can be changed with acquisition_set_period(); the
 * change is kept in RAM only (back to the profile value at reboot). */
#define ACQ_PERIOD_MIN_MS  10
#define ACQ_PERIOD_MAX_MS  (ACQ_MAX_S * 1000u)
uint32_t acquisition_period(int idx);

/** Reply time of sensor idx, in ms: the longest valid reply of its last
 * acquisition (*measured = true), else the profile's reply_ms (*measured =
 * false). 0 = unknown. Call it while no acquisition is running. */
uint32_t acquisition_reply_ms(int idx, bool *measured);

/* Sets the period of sensors[idx] (period_ms = 0: back to the profile value).
 * 0 on success, -EINVAL (bad index or period out of range), -EBUSY if an
 * acquisition is running or the sensors are reserved. */
int acquisition_set_period(int idx, uint32_t period_ms);

/* Text command "period [<n> <ms>]" (arg = what follows "period"): without
 * argument lists the periods, otherwise sets one. Replies through out
 * (printk or the BLE output, same signature as report_out_t). */
int acquisition_period_command(const char *arg, void (*out)(const char *fmt, ...));

#endif
