/*
 * Sensor profile: Chelsea TriLux (3-channel fluorometer), UART RS232, 9600 8N1.
 *
 * The TriLux measures continuously and sends one line per second without
 * being asked ("listen only"):
 *
 * REPLY     "012.31, 006.10, 004.32\r\n"
 *              |       |       └ channel 2
 *              |       └ channel 1
 *              └ channel 0
 *
 * No checksum, values already in decimal: no conversion needed.
 *
 * Channels depend on the sensor part number (adapt as needed):
 *   2125-022 : Chl-a, R-phycoerythrin, phycocyanin
 *   2125-050 : Chl-a, nephelometer,    R-phycoerythrin
 *   2125-051 : Chl-a, nephelometer,    phycocyanin
 * Units: Chl-a in ug/L, nephelometer in FTU, phycobilins in ug/L Chl-a equivalent.
 *
 * For another sensor: copy this file, then adapt its 3 parts:
 *   1. SETTINGS   2. REPLY   3. PROFILE
 */
#include "sensor_profile.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>

/* ================================================================== */
/* 1. SETTINGS                                                        */
/* ================================================================== */

/* The values parse() hands to acquisition.c, in the order of the line */
#define OUT_CHANNEL_0   0
#define OUT_CHANNEL_1   1
#define OUT_CHANNEL_2   2
#define OUT_COUNT       3

/* A complete value always has 3 digits before the point: "012.31" */
#define DIGITS_BEFORE_POINT   3

/* ================================================================== */
/* 2. REPLY: "012.31, 006.10, 004.32" -> 3 numbers                    */
/* ================================================================== */

/*
 * If we start listening in the middle of a line, the first value is cut
 * ("2.31" instead of "012.31"). It is recognised because it does not have
 * 3 digits before the point: the whole line is then rejected.
 */
static bool is_complete_value(const char *text)
{
    while (*text == ' ') {
        text++;                           /* skip spaces */
    }
    if (*text == '-' || *text == '+') {
        text++;                           /* skip the sign */
    }
    for (int i = 0; i < DIGITS_BEFORE_POINT; i++) {
        if (!isdigit((unsigned char)text[i])) {
            return false;
        }
    }
    return text[DIGITS_BEFORE_POINT] == '.';
}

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

        if (count >= OUT_COUNT || !is_complete_value(piece)) {
            return -EBADMSG;              /* too many values, or a cut value */
        }
        out[count] = strtof(piece, &end); /* text -> decimal number (skips spaces) */
        while (*end == ' ') {
            end++;                        /* spaces after the number: allowed */
        }
        if (*end != '\0') {
            return -EBADMSG;              /* extra characters */
        }
        count++;
    }
    return (count == OUT_COUNT) ? count : -EBADMSG;   /* not enough values = error */
}

/* ================================================================== */
/* 3. PROFILE                                                         */
/* ================================================================== */

/* No calibration over the serial link: .cal_steps stays empty (NULL).
 * If needed, same approach as ezo_ec.c: CAL_MESSAGE / CAL_MEASURE / CAL_WAIT. */

/* Measured quantities, in parse() order ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Channel 0 (Chl-a)", "µg/L" },
    { "Channel 1", "" },
    { "Channel 2", "" },
};

const struct sensor_profile trilux_profile = {
    .name = "TriLux",
    .description = "3-channel fluorometer (Chelsea TriLux): chlorophyll a and phycobilins / turbidity",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_UART_A,        /* RS-232: go through an external MAX3232, or use RS232 if free */
    .baud = 9600,
    .eol = "\r\n",
    .acq_cmd = "",                   /* listen only: nothing is sent */
    .acq_period_ms = 3000,           /* the sensor outputs 1 line/s; we keep 1 in 3 */
    .acq_timeout_ms = 2500,          /* > 1 s: wait for the next complete line */
    .reply_ms = 1000,                /* up to one line interval (1 line/s) */
    .build_request = NULL,
    .parse = parse,
};
