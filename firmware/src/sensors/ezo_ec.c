/*
 * Sensor profile: Atlas Scientific EZO-EC (conductivity), I2C (address 100).
 *
 * SEND      "R"
 * REPLY     "3583,1935,1.88,1.002"
 *              |     |     |    └ seawater specific gravity  (SG)
 *              |     |     └ salinity                        (PSU)
 *              |     └ total dissolved solids                (ppm)
 *              └ conductivity                                (µS/cm)
 *
 * No checksum, values already in decimal: no conversion needed.
 * (The I2C status byte is removed by sensor_bus.c.)
 *
 * Probe setup beforehand: K,10 (K10 probe) and C,0 (continuous mode off).
 * If you disable outputs with O,TDS,0 or O,SG,0: change OUT_COUNT.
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
 */

/* Your calibration solutions, in µS/cm (adapt to what you actually have) */
#define LOW_SOLUTION_USCM    "12880"
#define HIGH_SOLUTION_USCM   "80000"

static const struct cal_step calibration_steps[] = {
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

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .description = "Conductivity, salinity, TDS and specific gravity (Atlas Scientific EZO-EC, K10 probe)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 100,                 /* EZO-EC default address */
    .i2c_wait_ms = 600,              /* measurement time of the R command */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .reply_ms = 600,                 /* i2c_wait_ms + the read (not measured yet) */
    .parse = parse,
    .cal_steps = calibration_steps,
    .n_cal_steps = ARRAY_SIZE(calibration_steps),
};
