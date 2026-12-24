/*
 * Sensor profile: Atlas Scientific EZO-EC (conductivity), UART or I2C:
 * choose with BUS at the end of the file, nothing else to change.
 *
 * The circuit itself must be in the same mode (green LED = UART, blue = I2C):
 *   UART -> I2C : "tx <n> I2C,100"      (<n> = sensor number)
 *   I2C -> UART : "tx <n> Baud,9600"
 *   or by hand  : PGND tied to TX at power-up
 *
 * SEND      "R"
 * REPLY     "3583,1935,1.88,1.002"
 *              |     |     |    └ seawater specific gravity  (SG)
 *              |     |     └ salinity                        (PSU)
 *              |     └ total dissolved solids                (ppm)
 *              └ conductivity                                (µS/cm)
 *
 * UART: "*OK" follows; only the 1st line is read, the rest is flushed before
 *       the next request. "*..." lines are not measurements: rejected.
 * I2C:  the status byte is removed by sensor_bus.c.
 *
 * Circuit setup beforehand (once, it keeps it in memory):
 *   tx <n> C,0     UART only: stops continuous mode (otherwise 1 unrequested reading/s)
 *   tx <n> K,10    K10 probe
 * If you disable outputs with O,TDS,0 or O,SG,0: change OUT_COUNT.
 *
 * Wiring (3.3 V), depending on BUS:
 *   GPIO_UART : EZO TX -> GPIO_2 (P1.12), EZO RX -> GPIO_1 (P1.03)
 *   UART_A    : EZO TX -> RXA, EZO RX -> TXA (CONN_UART1)
 *   I2C       : EZO TX -> SDA, EZO RX -> SCL (CONN_SC16IS752)
 *
 * For another sensor: copy this file, then adapt its 4 parts:
 *   1. SETTINGS   2. REPLY   3. CALIBRATION   4. PROFILE
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <zephyr/sys/util.h>      /* ARRAY_SIZE */

/* ================================================================== */
/* 1. SETTINGS                                                        */
/* ================================================================== */

/* The values parse() hands to acquisition.c, in the order of the reply */
#define OUT_CONDUCTIVITY   0
#define OUT_TDS            1
#define OUT_SALINITY       2
#define OUT_SG             3
#define OUT_COUNT          4

/* ================================================================== */
/* 2. REPLY: "3583,1935,1.88,1.002" -> 4 numbers                      */
/* ================================================================== */

static int parse(const char *reply, float *out, size_t max)
{
    char text[SENSOR_LINE_MAX];
    int count = 0;

    if (reply[0] == '*') {
        return -EAGAIN;                   /* *OK, *ER...: not a measurement */
    }
    if (max < OUT_COUNT || strlen(reply) >= sizeof(text)) {
        return -EBADMSG;
    }
    strcpy(text, reply);                  /* strtok_r modifies the text: work on a copy */

    /* Split at each comma and convert each piece */
    char *save;

    for (char *piece = strtok_r(text, ",", &save); piece; piece = strtok_r(NULL, ",", &save)) {
        char *end;

        if (count >= OUT_COUNT) {
            return -EBADMSG;              /* too many values */
        }
        out[count] = strtof(piece, &end); /* text -> decimal number */
        if (end == piece || *end != '\0') {
            return -EBADMSG;              /* not a number */
        }
        count++;
    }
    return (count == OUT_COUNT) ? count : -EBADMSG;   /* not enough values = error */
}

/* ================================================================== */
/* 3. CALIBRATION: "cal" command in the terminal                      */
/* ================================================================== */
/*
 * Each line is a step, run in order:
 *   CAL_MESSAGE("...")  shows an instruction and waits for Enter (q = cancel)
 *   CAL_COMMAND("...")  sends the command to the probe and shows its reply
 *   CAL_MEASURE(n)      shows n measurements (1 per second) to check stability
 *   CAL_WAIT(s)         waits s seconds
 *
 * EZO-EC commands used:
 *   Cal,clear        clears the previous calibration
 *   Cal,dry          "dry" point (probe in air, clean and dry)
 *   Cal,low,<n>      low point:  <n> = conductivity of the solution, in µS/cm
 *   Cal,high,<n>     high point: <n> = conductivity of the solution, in µS/cm
 *   Cal,?            shows the state ("?CAL,2" = 2 points + dry)
 * Over UART, a command answers "*OK" (or "*ER" if refused).
 */

/* Your calibration solutions, in µS/cm (adapt to what you actually have) */
#define LOW_SOLUTION_USCM    "12880"
#define HIGH_SOLUTION_USCM   "80000"

static const struct cal_step calibration_steps[] = {
    CAL_COMMAND("C,0"),                 /* UART only (see CAL_SKIP): no continuous mode */

    /* --- Dry point ---------------------------------------------------- */
    CAL_MESSAGE("K10 probe connected. Rinse it with distilled water, dry it and leave it IN THE AIR."),
    CAL_COMMAND("Cal,clear"),
    CAL_MEASURE(3),
    CAL_COMMAND("Cal,dry"),

    /* --- Low point ---------------------------------------------------- */
    CAL_MESSAGE("Put the probe in the LOW solution (" LOW_SOLUTION_USCM " uS/cm)."),
    CAL_WAIT(30),                       /* let the reading settle */
    CAL_MEASURE(5),                     /* check that the values are stable */
    CAL_COMMAND("Cal,low," LOW_SOLUTION_USCM),

    /* --- High point --------------------------------------------------- */
    CAL_MESSAGE("Rinse the probe, then put it in the HIGH solution (" HIGH_SOLUTION_USCM " uS/cm)."),
    CAL_WAIT(30),
    CAL_MEASURE(5),
    CAL_COMMAND("Cal,high," HIGH_SOLUTION_USCM),

    /* --- Check -------------------------------------------------------- */
    CAL_COMMAND("Cal,?"),               /* should answer ?CAL,2 */
    CAL_MESSAGE("Done. Rinse the probe."),
};

/* ================================================================== */
/* 4. PROFILE                                                         */
/* ================================================================== */

/* Measured quantities, in parse() order ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Conductivity", "µS/cm" },
    { "TDS", "ppm" },
    { "Salinity", "PSU" },
    { "Specific gravity", "SG" },
};

/* THE ONLY LINE TO CHANGE: SENSOR_BUS_I2C, or a serial port
 * (SENSOR_BUS_GPIO_UART, SENSOR_BUS_UART_A, SENSOR_BUS_UART_B, SENSOR_BUS_RS232) */
#define BUS    SENSOR_BUS_GPIO_UART

/* The 1st calibration step does not exist in I2C mode: skipped */
#define CAL_SKIP    ((BUS == SENSOR_BUS_I2C) ? 1 : 0)

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .description = "Conductivity, salinity, TDS and specific gravity (Atlas Scientific EZO-EC, K10 probe)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = BUS,
    .baud = 9600,                    /* UART: EZO default baud rate */
    .eol = "\r",
    .i2c_addr = 100,                 /* I2C: default address */
    .i2c_wait_ms = 600,              /* I2C: measurement time of the R command */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    /* UART: 457 ms measured (stats, 2026-12-16). I2C: not measured yet */
    .reply_ms = (BUS == SENSOR_BUS_I2C) ? 600 : 460,
    .build_request = NULL,           /* UART: "R" + "\r" */
    .parse = parse,
    .cal_steps = &calibration_steps[CAL_SKIP],
    .n_cal_steps = ARRAY_SIZE(calibration_steps) - CAL_SKIP,
};
