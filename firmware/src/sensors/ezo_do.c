/*
 * Sensor profile: Atlas Scientific EZO-DO (dissolved oxygen, galvanic probe),
 * UART or I2C: choose with BUS at the end of the file, nothing else to change.
 *
 * The circuit itself must be in the same mode (green LED = UART, blue = I2C):
 *   UART -> I2C : "tx <n> I2C,97"       (<n> = sensor number)
 *   I2C -> UART : "tx <n> Baud,9600"
 *   or by hand  : PGND tied to TX at power-up
 *
 * SEND      "R"
 * REPLY     "7.82"
 *              └ dissolved oxygen (mg/L)
 *
 * THE VALUE IS NOT CORRECTED: the circuit computes it for fresh water at 20 °C
 * and 101.3 kPa, and goes back to that at each power-up. In cold or salt water
 * it is not the real concentration: correct it afterwards with the measured
 * temperature and salinity (or send T,<°C> and S,<ppt>,ppt after power-up).
 *
 * UART: "*OK" follows; only the 1st line is read, the rest is flushed before
 *       the next request. "*..." lines are not measurements: rejected.
 * I2C:  the status byte is removed by sensor_bus.c.
 *
 * Circuit setup beforehand (once, it keeps it in memory):
 *   tx <n> C,0     UART only: stops continuous mode (on by default)
 *   Leave the outputs as they are (mg/L only): with O,%,1 the reply has
 *   2 values and is rejected.
 *
 * Wiring (3.3 V), depending on BUS:
 *   UART_A    : EZO TX -> RXA, EZO RX -> TXA (CONN_UART1)
 *   I2C       : EZO TX -> SDA, EZO RX -> SCL (CONN_SC16IS752)
 *
 * To use it: add "&ezo_do_profile," at the end of sensors[] (sensor_profile.h).
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <errno.h>
#include <zephyr/sys/util.h>      /* ARRAY_SIZE */

/* ================================================================== */
/* 1. SETTINGS                                                        */
/* ================================================================== */

/* The value parse() hands to acquisition.c */
#define OUT_OXYGEN         0
#define OUT_COUNT          1

/* ================================================================== */
/* 2. REPLY: "7.82" -> 1 number                                       */
/* ================================================================== */

static int parse(const char *reply, float *out, size_t max)
{
    char *end;

    if (reply[0] == '*') {
        return -EAGAIN;                   /* *OK, *ER...: not a measurement */
    }
    if (max < OUT_COUNT) {
        return -EBADMSG;
    }

    float mg_per_l = strtof(reply, &end); /* text -> decimal number */

    if (end == reply || *end != '\0') {
        return -EBADMSG;                  /* not a number, or several values */
    }
    out[OUT_OXYGEN] = mg_per_l;
    return OUT_COUNT;
}

/* ================================================================== */
/* 3. CALIBRATION: "cal" command in the terminal                      */
/* ================================================================== */
/*
 * One point, in air. Over UART, each Cal,... command answers "*OK" (or "*ER"
 * if refused): that is what gets displayed.
 *
 * EZO-DO commands used:
 *   Cal,clear    clears the previous calibration
 *   Cal          calibrates to the oxygen of the air
 *   Cal,?        shows the state ("?Cal,1" = 1 point, "?Cal,2" = 2 points)
 * There is also Cal,0 (probe in a zero oxygen solution): only useful to
 * measure water with very little oxygen.
 */

static const struct cal_step calibration_steps[] = {
    CAL_COMMAND("C,0"),                 /* UART only (see CAL_SKIP): no continuous mode */

    CAL_MESSAGE("Take the probe out of its bottle, rinse the tip and let it hang IN THE AIR for about 1 hour."),
    CAL_COMMAND("Cal,clear"),
    CAL_MEASURE(10),                    /* check that the values are stable */
    CAL_MESSAGE("Are the values stable? Enter to calibrate."),
    CAL_COMMAND("Cal"),

    /* --- Check -------------------------------------------------------- */
    CAL_MEASURE(3),                     /* should be close to 9.09 mg/L */
    CAL_COMMAND("Cal,?"),               /* should answer ?Cal,1 */
    CAL_MESSAGE("Done."),
};

/* ================================================================== */
/* 4. PROFILE                                                         */
/* ================================================================== */

/* Measured quantity ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Raw oxygen", "mg/L" },           /* not corrected, see the top of the file */
};

/* THE ONLY LINE TO CHANGE: SENSOR_BUS_I2C, or a serial port
 * (SENSOR_BUS_GPIO_UART, SENSOR_BUS_UART_A, SENSOR_BUS_UART_B, SENSOR_BUS_RS232) */
#define BUS    SENSOR_BUS_UART_A

/* The 1st calibration step does not exist in I2C mode: skipped */
#define CAL_SKIP    ((BUS == SENSOR_BUS_I2C) ? 1 : 0)

const struct sensor_profile ezo_do_profile = {
    .name = "EZO-DO",
    .description = "Dissolved oxygen (Atlas Scientific EZO-DO, galvanic probe)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = BUS,
    .baud = 9600,                    /* UART: EZO default baud rate */
    .eol = "\r",
    .i2c_addr = 97,                  /* I2C: default address */
    .i2c_wait_ms = 600,              /* I2C: measurement time of the R command */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .reply_ms = 0,                   /* not measured yet (about 600 ms expected) */
    .build_request = NULL,           /* UART: "R" + "\r" */
    .parse = parse,
    .cal_steps = &calibration_steps[CAL_SKIP],
    .n_cal_steps = ARRAY_SIZE(calibration_steps) - CAL_SKIP,
};
