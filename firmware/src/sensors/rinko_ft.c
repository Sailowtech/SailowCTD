/*
 * Sensor profile: RINKO FT (ARO-FT), UART.
 *
 * SEND      "stdo,CS,\r\n"
 * REPLY     "stdo,TTTT,DDDD,CS,\r\n"
 *             |     |     |    └ checksum        (2 hex characters)
 *             |     |     └ raw oxygen          (4 hex characters)
 *             |     └ raw temperature           (4 hex characters)
 *             └ command name
 *
 * For another sensor: copy this file, then adapt its 6 parts:
 *   1. SETTINGS   2. CHECKSUM   3. REQUEST   4. REPLY   5. CALIBRATION   6. PROFILE
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>
#include <zephyr/sys/printk.h>

/* ================================================================== */
/* 1. SETTINGS: everything you may want to change                    */
/* ================================================================== */

/* Conversion: temperature [°C] = TTTT / 1000 - 5 */
#define TEMP_RAW_PER_DEGREE   1000.0f
#define TEMP_OFFSET_DEGREES   5.0f

/* Conversion: oxygen [µmol/L] = DDDD / 100 */
#define OXYGEN_RAW_PER_UNIT   100.0f

/* The values parse() hands to acquisition.c, in this order */
#define OUT_TEMPERATURE       0
#define OUT_OXYGEN            1
#define OUT_COUNT             2

/* ================================================================== */
/* 2. CHECKSUM: add up the characters, then invert the bits          */
/* ================================================================== */

static uint8_t checksum(const char *text, size_t length)
{
    uint8_t sum = 0;                  /* uint8_t: wraps to 0 after 255 */

    for (size_t i = 0; i < length; i++) {
        sum += text[i];
    }
    return ~sum;                      /* ~ inverts every bit */
}

/* ================================================================== */
/* 3. REQUEST: "command,CS,\r\n"                                      */
/* ================================================================== */

static size_t build_request(const char *cmd, char *out, size_t size)
{
    /* Step 1: "stdo," */
    int length = snprintk(out, size, "%s,", cmd);

    if (length < 0 || (size_t)length + 5 > size) {   /* 5 = "CS,\r\n" */
        return 0;
    }

    /* Step 2: checksum of "stdo," */
    uint8_t cs = checksum(out, length);

    /* Step 3: "stdo,CS,\r\n"  (%02X = 2 hex characters) */
    length += snprintk(out + length, size - length, "%02X,\r\n", cs);
    return length;
}

/* ================================================================== */
/* 4. REPLY: check the checksum, then convert                        */
/* ================================================================== */

/* "1A2B" -> 6699. Returns false if it is not 4 hex characters. */
static bool read_hex4(const char *text, uint32_t *value)
{
    char *end;

    if (strlen(text) != 4) {
        return false;
    }
    *value = strtoul(text, &end, 16);     /* 16 = hexadecimal */
    return *end == '\0';
}

/* reply = "stdo,TTTT,DDDD,CS,"  (without \r\n) */
static int parse(const char *reply, float *out, size_t max)
{
    char text[SENSOR_LINE_MAX];
    size_t length = strlen(reply);

    if (max < OUT_COUNT) {
        return -ENOMEM;
    }
    if (length < 4 || length >= sizeof(text)) {
        return -EBADMSG;
    }

    /* --- Step 1: is the received checksum right? -------------------- */
    /* The reply ends with ",CS,": isolate the 2 CS characters */
    char received_text[3] = { reply[length - 3], reply[length - 2], '\0' };
    char *end;
    long received = strtol(received_text, &end, 16);

    if (reply[length - 4] != ',' || reply[length - 1] != ',' || *end != '\0') {
        return -EBADMSG;
    }
    /* The checksum covers everything before it (comma included) */
    if (checksum(reply, length - 3) != received) {
        return -EBADMSG;
    }

    /* --- Step 2: split into  "stdo" / "TTTT" / "DDDD" -------------- */
    memcpy(text, reply, length - 4);      /* drop ",CS," */
    text[length - 4] = '\0';

    char *save;
    char *name        = strtok_r(text, ",", &save);
    char *temp_text   = strtok_r(NULL, ",", &save);
    char *oxygen_text = strtok_r(NULL, ",", &save);
    char *too_much    = strtok_r(NULL, ",", &save);   /* must stay empty */

    if (!name || !temp_text || !oxygen_text || too_much) {
        return -EBADMSG;
    }

    /* --- Step 3: hexadecimal -> number -> physical value ------------ */
    uint32_t temp_raw, oxygen_raw;

    if (!read_hex4(temp_text, &temp_raw) || !read_hex4(oxygen_text, &oxygen_raw)) {
        return -EBADMSG;
    }
    out[OUT_TEMPERATURE] = temp_raw / TEMP_RAW_PER_DEGREE - TEMP_OFFSET_DEGREES;
    out[OUT_OXYGEN]      = oxygen_raw / OXYGEN_RAW_PER_UNIT;
    return OUT_COUNT;
}

/* ================================================================== */
/* 5. CALIBRATION: not defined yet                                    */
/* ================================================================== */
/*
 * The RINKO FT calibration commands must be taken from its manual.
 * To add them: uncomment this template, replace the commands, add
 * #include <zephyr/sys/util.h> and the 2 lines .cal_steps / .n_cal_steps
 * to the profile. The checksum is added automatically by build_request().
 *
 * static const struct cal_step calibration_steps[] = {
 *     CAL_MESSAGE("Put the probe in oxygen-free water (0 %)."),
 *     CAL_WAIT(60),
 *     CAL_MEASURE(5),
 *     CAL_COMMAND("<command from the manual>"),
 *     CAL_MESSAGE("Put the probe in oxygen-saturated air (100 %)."),
 *     CAL_WAIT(60),
 *     CAL_MEASURE(5),
 *     CAL_COMMAND("<command from the manual>"),
 * };
 */

/* ================================================================== */
/* 6. PROFILE                                                         */
/* ================================================================== */

/* Measured quantities, in parse() order ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Temperature", "°C" },
    { "Dissolved oxygen", "µmol/L" },
};

const struct sensor_profile rinko_ft_profile = {
    .name = "RINKO FT",
    .description = "Dissolved oxygen and temperature (JFE Advantech RINKO FT)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_RS232,         /* connector RS232_OUTPUT1 (MAX3232) */
    .baud = 38400,
    .eol = "\r\n",
    .acq_cmd = "stdo",
    .acq_period_ms = 1000,           /* the sensor measures about once per second */
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .reply_ms = 0,                   /* not measured yet: fill in from the stats */
    .build_request = build_request,
    .parse = parse,
};
