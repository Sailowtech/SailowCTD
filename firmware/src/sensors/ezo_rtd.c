/*
 * Sensor profile: Atlas Scientific EZO-RTD (temperature, PT-100 / PT-1000
 * probe), UART or I2C: choose with BUS at the end of the file, nothing else to change.
 *
 * The circuit itself must be in the same mode (green LED = UART, blue = I2C):
 *   UART -> I2C : "tx <n> I2C,102"      (<n> = sensor number)
 *   I2C -> UART : "tx <n> Baud,9600"
 *   or by hand  : PGND tied to TX at power-up
 *
 * SEND      "R"
 * REPLY     "25.104"
 *              └ temperature (°C)
 *
 * "-1023.000" = no probe connected (or broken wire): rejected.
 * UART: "*OK" follows; only the 1st line is read, the rest is flushed before
 *       the next request. "*..." lines are not measurements: rejected.
 * I2C:  the status byte is removed by sensor_bus.c.
 *
 * Circuit setup beforehand (once, it keeps it in memory):
 *   tx <n> C,0     UART only: stops continuous mode (on by default)
 *   tx <n> S,c     degrees Celsius (default)
 *
 * Wiring (3.3 V), depending on BUS:
 *   RS232     : uart0, once its pins are moved from the MAX3232 to the GPIO
 *               connector in boards/ctd.overlay (see casing/freecad/drawings/wiring.pdf):
 *               EZO TX -> GPIO_6 (P1.04), EZO RX -> GPIO_7 (P1.01).
 *               Never wire the EZO to RS232_OUTPUT1: RS-232 levels.
 *   UART_A    : EZO TX -> RXA, EZO RX -> TXA (CONN_UART1), nothing to move
 *   I2C       : EZO TX -> SDA, EZO RX -> SCL (CONN_SC16IS752), nothing to move
 *
 * To use it: add "&ezo_rtd_profile," at the end of sensors[] (sensor_profile.h).
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <errno.h>
#include <zephyr/sys/util.h>      /* ARRAY_SIZE */

/* ================================================================== */
/* 1. SETTINGS                                                        */
/* ================================================================== */

/* The value parse() hands to acquisition.c */
#define OUT_TEMPERATURE    0
#define OUT_COUNT          1

/* The circuit answers -1023.000 without a probe. Its range starts at -126 °C. */
#define NO_PROBE_BELOW_C   (-1000.0f)

/* ================================================================== */
/* 2. REPLY: "25.104" -> 1 number                                     */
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

    float celsius = strtof(reply, &end);  /* text -> decimal number */

    if (end == reply || *end != '\0') {
        return -EBADMSG;                  /* not a number */
    }
    if (celsius < NO_PROBE_BELOW_C) {
        return -ENODATA;                  /* no probe */
    }
    out[OUT_TEMPERATURE] = celsius;
    return OUT_COUNT;
}

/* ================================================================== */
/* 3. CALIBRATION: "cal" command in the terminal                      */
/* ================================================================== */
/*
 * One point, at any known temperature. Over UART, each Cal,... command
 * answers "*OK" (or "*ER" if refused): that is what gets displayed.
 *
 * EZO-RTD commands used:
 *   Cal,clear    clears the previous calibration
 *   Cal,<t>      calibrates at <t> °C
 *   Cal,?        shows the state ("?Cal,1" = calibrated)
 */

/* Temperature of your reference bath, in °C (0 = crushed ice and water, stirred) */
#define REFERENCE_C    "0.00"

static const struct cal_step calibration_steps[] = {
    CAL_COMMAND("C,0"),                 /* UART only (see CAL_SKIP): no continuous mode */

    CAL_MESSAGE("Put the probe in the reference bath (" REFERENCE_C " degC) and stir."),
    CAL_COMMAND("Cal,clear"),
    CAL_WAIT(60),                       /* let the reading settle */
    CAL_MEASURE(5),                     /* check that the values are stable */
    CAL_MESSAGE("Are the values stable? Enter to calibrate."),
    CAL_COMMAND("Cal," REFERENCE_C),

    /* --- Check -------------------------------------------------------- */
    CAL_MEASURE(3),
    CAL_COMMAND("Cal,?"),               /* should answer ?Cal,1 */
    CAL_MESSAGE("Done."),
};

/* ================================================================== */
/* 4. PROFILE                                                         */
/* ================================================================== */

/* Measured quantity ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Temperature", "°C" },
};

/* THE ONLY LINE TO CHANGE: SENSOR_BUS_I2C, or a serial port
 * (SENSOR_BUS_GPIO_UART, SENSOR_BUS_UART_A, SENSOR_BUS_UART_B, SENSOR_BUS_RS232) */
#define BUS    SENSOR_BUS_RS232

/* The 1st calibration step does not exist in I2C mode: skipped */
#define CAL_SKIP    ((BUS == SENSOR_BUS_I2C) ? 1 : 0)

const struct sensor_profile ezo_rtd_profile = {
    .name = "EZO-RTD",
    .description = "Water temperature (Atlas Scientific EZO-RTD, PT-1000 probe)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = BUS,
    .baud = 9600,                    /* UART: EZO default baud rate */
    .eol = "\r",
    .i2c_addr = 102,                 /* I2C: default address */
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
