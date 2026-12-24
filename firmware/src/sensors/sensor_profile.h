#ifndef SENSOR_PROFILE_H
#define SENSOR_PROFILE_H

#include <stdint.h>
#include <zephyr/sys/util.h>   /* ARRAY_SIZE */
#include <stddef.h>

#define SENSOR_LINE_MAX 96   /* max frame size (request or reply) */

/*
 * Where the sensor is connected on the PCB:
 *   RS232   : connector RS232_OUTPUT1 (nRF UART -> MAX3232)
 *   UART_A  : connector CONN_UART1, TXA/RXA (SC16IS752 bridge, 3.3 V levels)
 *   UART_B  : connector CONN_UART1, TXB/RXB (SC16IS752 bridge, 3.3 V levels)
 *   GPIO_UART : GPIO connector, GPIO_1 = TX, GPIO_2 = RX (native UART, 3.3 V,
 *             defined in boards/ctd.overlay)
 *   I2C     : I2C bus (connector CONN_SC16IS752: SCL, SDA, 3.3 V, GND)
 */
enum sensor_bus {
    SENSOR_BUS_RS232 = 0,
    SENSOR_BUS_UART_A,
    SENSOR_BUS_UART_B,
    SENSOR_BUS_GPIO_UART,
    SENSOR_BUS_I2C,
};
#define SENSOR_N_UART_PORTS 4   /* RS232, UART_A, UART_B, GPIO_UART */

/*
 * Calibration steps, described in sensors/<sensor>.c (see ezo_ec.c).
 *   CAL_MESSAGE("text")    shows an instruction, waits for Enter (q = cancel)
 *   CAL_COMMAND("cmd")     sends the command to the sensor and shows its reply
 *   CAL_MEASURE(n)         shows n measurements (1 per second) to check stability
 *   CAL_WAIT(s)            waits s seconds
 */
enum cal_step_type {
    CAL_STEP_MESSAGE,
    CAL_STEP_COMMAND,
    CAL_STEP_MEASURE,
    CAL_STEP_WAIT,
};

struct cal_step {
    enum cal_step_type type;
    const char *text;    /* MESSAGE: instruction, COMMAND: command */
    uint32_t value;      /* MEASURE: number of measurements, WAIT: seconds */
};

#define CAL_MESSAGE(txt)   { .type = CAL_STEP_MESSAGE, .text = (txt) }
#define CAL_COMMAND(cmd)   { .type = CAL_STEP_COMMAND, .text = (cmd) }
#define CAL_MEASURE(n)     { .type = CAL_STEP_MEASURE, .value = (n) }
#define CAL_WAIT(s)        { .type = CAL_STEP_WAIT,    .value = (s) }

/* One measured quantity, in the order parse() fills out[] */
struct sensor_field {
    const char *name;           /* "Temperature" */
    const char *unit;           /* "°C" ("" if unitless) */
};

/*
 * Sensor profile: everything specific to a sensor (frames, checksum,
 * conversion) lives in sensors/<sensor>.c.
 */
struct sensor_profile {
    const char *name;
    const char *description;    /* what it is, in one line ("sensors" command) */
    const struct sensor_field *fields;   /* measured quantities ("sensors" command) */
    uint8_t n_fields;
    enum sensor_bus bus;
    uint16_t i2c_addr;          /* I2C: 7-bit address */
    uint32_t i2c_wait_ms;       /* I2C: delay before reading */
    uint32_t baud;              /* UART: baud rate (8N1) */
    const char *eol;            /* UART: end of line of the reply ("\r\n", "\r", "\n") */
    const char *acq_cmd;        /* command sent for each measurement */
    uint32_t acq_period_ms;     /* > reply_ms, otherwise slots are skipped ("late") */
    uint32_t acq_timeout_ms;    /* < acq_period_ms */
    uint32_t reply_ms;          /* usual time from the request to the complete reply:
                                 * the "reply_ms" of the "stats" line after a "start".
                                 * Used to warn about a too short "period".
                                 * 0 = not measured yet */

    /* UART, optional: builds the complete frame to send (checksum, eol...).
     * Returns its length, 0 if too long. NULL = acq_cmd + eol. */
    size_t (*build_request)(const char *cmd, char *out, size_t size);

    /* Validates (checksum) and converts the raw reply, without eol.
     * Fills out[] with the physical values (°C, µmol/L, ...).
     * Returns the number of values (>0) or a negative code. */
    int (*parse)(const char *line, float *out, size_t max);

    /* Calibration steps (see cal_step above). NULL = no calibration. */
    const struct cal_step *cal_steps;
    uint8_t n_cal_steps;
};

extern const struct sensor_profile rinko_ft_profile;
extern const struct sensor_profile ezo_ec_profile;
extern const struct sensor_profile ezo_rtd_profile;
extern const struct sensor_profile ezo_do_profile;
extern const struct sensor_profile bar30_profile;
extern const struct sensor_profile trilux_profile;

/*
 * Table of the sensors acquired by "start": THE ONLY PLACE TO EDIT.
 *
 * Change a sensor : replace its line.
 * Add a sensor    : write sensors/<sensor>.c (built automatically),
 *                   add its extern above and a line AT THE END here.
 *
 * The order = sensor number stored in every measurement on the SD card:
 * append at the end, otherwise older measurements point to the wrong sensor.
 * One sensor per serial port (and per I2C address): a duplicate is
 * reported at boot and ignored. One acquisition thread is created per line.
 */
static const struct sensor_profile *const sensors[] = {
    &rinko_ft_profile,          /* 0 : RS232 */
    &ezo_ec_profile,            /* 1 : GPIO_UART ; UART or I2C: BUS in ezo_ec.c */
    
};
#define N_SENSORS ((int)ARRAY_SIZE(sensors))

#endif /* SENSOR_PROFILE_H */
