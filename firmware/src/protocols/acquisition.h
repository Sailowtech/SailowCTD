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

#endif
