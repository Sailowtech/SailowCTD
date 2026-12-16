/*
 * Sensor profile: Atlas Scientific EZO-EC (conductivity), in UART mode.
 * (I2C version: ezo.c)
 *
 * Switching the circuit to UART: "tx 1 Baud,9600" over I2C, or PGND tied to
 * TX at power-up (green LED = UART, blue = I2C).
 *
 * SEND      "R\r"
 * REPLY     "3583,1935,1.88,1.002\r"   then   "*OK\r"
 *              |     |     |    └ seawater specific gravity  (SG)
 *              |     |     └ salinity                        (PSU)
 *              |     └ total dissolved solids                (ppm)
 *              └ conductivity                                (µS/cm)
 *
 * Only the 1st line is read; the "*OK" that follows is flushed before the next request.
 * "*..." lines (*OK, *ER, *RE, *WA...) are not measurements: rejected.
 *
 * Circuit setup beforehand (once, it keeps it in memory):
 *   tx 1 C,0     stops continuous mode (otherwise 1 unrequested reading/s)
 *   tx 1 K,10    K10 probe
 *
 * Wiring (3.3 V), depending on .bus:
 *   GPIO_UART : EZO TX -> GPIO_2 (P1.12), EZO RX -> GPIO_1 (P1.03)
 *   UART_A    : EZO TX -> RXA, EZO RX -> TXA (CONN_UART1)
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
 * Same steps as ezo.c. Over UART, each Cal,... command answers "*OK"
 * (or "*ER" if refused): that is what gets displayed.
 */

/* Your calibration solutions, in µS/cm (adapt to what you actually have) */
#define LOW_SOLUTION_USCM    "12880"
#define HIGH_SOLUTION_USCM   "80000"

static const struct cal_step calibration_steps[] = {
    CAL_COMMAND("C,0"),                 /* just in case: no continuous mode */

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

const struct sensor_profile ezo_ec_uart_profile = {
    .name = "EZO-EC",
    .description = "Conductivity, salinity, TDS and specific gravity (Atlas Scientific EZO-EC, K10 probe)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_GPIO_UART,     /* GPIO_1 = TX, GPIO_2 = RX; or SENSOR_BUS_UART_A (CONN_UART1) */
    .baud = 9600,                    /* EZO default baud rate */
    .eol = "\r",
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .reply_ms = 460,                 /* measured: 457 ms for "R" (stats, 2026-12-16) */
    .build_request = NULL,           /* "R" + "\r" */
    .parse = parse,
    .cal_steps = calibration_steps,
    .n_cal_steps = ARRAY_SIZE(calibration_steps),
};
