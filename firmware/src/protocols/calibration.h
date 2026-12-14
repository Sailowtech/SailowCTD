#ifndef CALIBRATION_H
#define CALIBRATION_H

#include <stddef.h>

/* Reads a line from the keyboard (with echo and backspace). Returns its length. */
size_t console_read_line(char *buf, size_t size);

/*
 * "cal" command: for each sensor that has calibration steps (cal_steps in
 * its profile), asks whether to calibrate it, then runs the steps one by one.
 */
void calibration_run(void);

#endif /* CALIBRATION_H */
