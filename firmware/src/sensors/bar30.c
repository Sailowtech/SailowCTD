/*
 * Sensor profile: Blue Robotics Bar30 (pressure and depth, 300 m), I2C.
 * Chip: TE MS5837-30BA, address 0x76, 3.3 V.
 *
 * Unlike the other sensors, the chip does not talk in text: it gives two raw
 * numbers (pressure, temperature), corrected with 6 factory coefficients read
 * from its memory. bar30_query() does all of that and answers in text, like
 * an EZO:
 *
 * COMMAND   "R"
 * REPLY     "39998,1982"
 *              |     └ temperature of the chip (0.01 °C): close to the water, but
 *              |       late and less accurate than a real probe (EZO-RTD)
 *              └ absolute pressure             (0.1 mbar)
 *
 * COMMAND   "Zero"      the current pressure becomes the surface (depth 0)
 * REPLY     "Surface: 1013.2 mbar"
 *
 * Wiring: CONN_SC16IS752 (SCL, SDA, 3.3V, GND).
 *
 * To use it:
 *   1. sensor_profile.h: add "&bar30_profile," at the end of sensors[].
 *   2. sensor_bus.c, sensor_bus_command(): the I2C access there only knows the
 *      EZO text protocol, so call bar30_query() for this sensor:
 *
 *        extern int bar30_query(const struct sensor_profile *p, const char *cmd,
 *                               char *resp, size_t size, k_timeout_t timeout);
 *        ...
 *        rc = (p == &bar30_profile)      ? bar30_query(p, cmd, resp, size, timeout)
 *             : (p->bus == SENSOR_BUS_I2C) ? sensor_bus_i2c_query(...)
 *                                          : uart_query(...);
 *
 *      Without step 2 the sensor shows as "absent" (error -5).
 */
#include "sensor_profile.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>      /* ARRAY_SIZE */

/* ================================================================== */
/* 1. SETTINGS                                                        */
/* ================================================================== */

/* The values parse() hands to acquisition.c */
#define OUT_PRESSURE       0
#define OUT_DEPTH          1
#define OUT_TEMPERATURE    2
#define OUT_COUNT          3

/* Depth = (pressure - surface pressure) / (density * gravity) */
#define WATER_DENSITY      1025.0f    /* kg/m3: sea 1025, fresh water 997 */
#define GRAVITY            9.80665f   /* m/s2 */

/* Surface pressure until "Zero" is sent, in 0.1 mbar (kept in RAM: back to
 * this value at each boot). 10 mbar of weather = 10 cm of depth. */
#define DEFAULT_SURFACE    10133

/* "Zero" is refused outside this range (0.1 mbar): the probe is not in air */
#define SURFACE_MIN        8000
#define SURFACE_MAX        11000
#define ZERO_READINGS      10         /* averaged by "Zero" */

/* MS5837 commands */
#define CMD_RESET          0x1E
#define CMD_PROM           0xA0       /* 7 words: 0xA0, 0xA2 ... 0xAC */
#define CMD_CONVERT_D1     0x4A       /* pressure, best resolution (OSR 8192) */
#define CMD_CONVERT_D2     0x5A       /* temperature, best resolution */
#define CMD_READ_ADC       0x00

#define RESET_MS           10
#define CONVERT_MS         20         /* 18.1 ms max at OSR 8192 */
#define PROM_WORDS         7

/* ================================================================== */
/* 2. CHIP: raw numbers -> pressure and temperature                   */
/* ================================================================== */

static const struct device *const i2c_dev = DEVICE_DT_GET(DT_ALIAS(sensor_i2c));

/* Factory data. [0] = checksum (4 upper bits), [1..6] = coefficients C1..C6 */
static uint16_t prom[PROM_WORDS];
static bool prom_ok;

static int32_t surface = DEFAULT_SURFACE;     /* 0.1 mbar */

/* 4-bit checksum of the factory data (algorithm of the datasheet) */
static uint8_t crc4(const uint16_t *words)
{
    uint16_t rem = 0;

    for (int i = 0; i < 16; i++) {            /* 7 words + one at 0, byte by byte */
        uint16_t w = (i / 2 < PROM_WORDS) ? words[i / 2] : 0;

        if (i / 2 == 0) {
            w &= 0x0FFF;                      /* without the checksum itself */
        }
        rem ^= (i % 2) ? (w & 0xFF) : (w >> 8);
        for (int bit = 0; bit < 8; bit++) {
            rem = (rem & 0x8000) ? (rem << 1) ^ 0x3000 : rem << 1;
        }
    }
    return rem >> 12;
}

/* Datasheet formulas, 1st then 2nd order.
 * d1, d2: raw pressure and temperature. Results in 0.1 mbar and 0.01 °C. */
static void compensate(const uint16_t *c, uint32_t d1, uint32_t d2,
                       int32_t *pressure, int32_t *temperature)
{
    int64_t dt   = (int64_t)d2 - ((int64_t)c[5] << 8);
    int64_t temp = 2000 + dt * c[6] / (1LL << 23);
    int64_t off  = ((int64_t)c[2] << 16) + dt * c[4] / (1LL << 7);
    int64_t sens = ((int64_t)c[1] << 15) + dt * c[3] / (1LL << 8);
    int64_t t2   = (temp - 2000) * (temp - 2000);
    int64_t ti, offi, sensi;

    if (temp < 2000) {                        /* below 20 °C */
        ti    = 3 * dt * dt / (1LL << 33);
        offi  = 3 * t2 / 2;
        sensi = 5 * t2 / 8;
        if (temp < -1500) {                   /* below -15 °C */
            int64_t t3 = (temp + 1500) * (temp + 1500);

            offi  += 7 * t3;
            sensi += 4 * t3;
        }
    } else {
        ti    = 2 * dt * dt / (1LL << 37);
        offi  = t2 / 16;
        sensi = 0;
    }
    off  -= offi;
    sens -= sensi;

    *temperature = (int32_t)(temp - ti);
    *pressure = (int32_t)((d1 * sens / (1LL << 21) - off) / (1LL << 13));
}

static int send_byte(uint16_t addr, uint8_t cmd)
{
    return i2c_write(i2c_dev, &cmd, 1, addr);
}

/* Reset, then factory data. Done at the first measurement and after an error. */
static int chip_init(uint16_t addr)
{
    uint8_t raw[2];
    int rc = send_byte(addr, CMD_RESET);

    if (rc) {
        return rc;
    }
    k_msleep(RESET_MS);

    for (int i = 0; i < PROM_WORDS; i++) {
        rc = i2c_burst_read(i2c_dev, addr, CMD_PROM + 2 * i, raw, sizeof(raw));
        if (rc) {
            return rc;
        }
        prom[i] = sys_get_be16(raw);
    }
    /* C1 = 0: memory read as zeros, whose checksum would be right */
    if (prom[1] == 0 || crc4(prom) != prom[0] >> 12) {
        return -EBADMSG;
    }
    prom_ok = true;
    return 0;
}

/* One conversion: 24-bit raw number */
static int convert(uint16_t addr, uint8_t cmd, uint32_t *value)
{
    uint8_t raw[3];
    int rc = send_byte(addr, cmd);

    if (rc) {
        return rc;
    }
    k_msleep(CONVERT_MS);
    rc = i2c_burst_read(i2c_dev, addr, CMD_READ_ADC, raw, sizeof(raw));
    if (rc) {
        return rc;
    }
    *value = sys_get_be24(raw);
    return (*value == 0) ? -ENODATA : 0;      /* 0 = conversion not done */
}

static int measure(uint16_t addr, int32_t *pressure, int32_t *temperature)
{
    uint32_t d1, d2;
    int rc = prom_ok ? 0 : chip_init(addr);

    if (rc == 0) {
        rc = convert(addr, CMD_CONVERT_D1, &d1);
    }
    if (rc == 0) {
        rc = convert(addr, CMD_CONVERT_D2, &d2);
    }
    if (rc) {
        prom_ok = false;                      /* unplugged? start again next time */
        return rc;
    }
    compensate(prom, d1, d2, pressure, temperature);
    return 0;
}

/* Sends cmd ("R" or "Zero") and writes the text reply in resp. Same arguments
 * and same results as sensor_bus_i2c_query(): 0, or an error < 0.
 * Takes about 45 ms ("Zero": 10 times that); the timeout is not needed. */
int bar30_query(const struct sensor_profile *p, const char *cmd, char *resp,
                size_t size, k_timeout_t timeout)
{
    int32_t pressure, temperature;
    int rc;

    ARG_UNUSED(timeout);
    if (!device_is_ready(i2c_dev)) {
        return -ENODEV;
    }

    if (strcmp(cmd, "R") == 0) {
        rc = measure(p->i2c_addr, &pressure, &temperature);
        if (rc == 0) {
            snprintk(resp, size, "%d,%d", pressure, temperature);
        }
        return rc;
    }

    if (strcmp(cmd, "Zero") == 0) {
        int32_t sum = 0;

        for (int i = 0; i < ZERO_READINGS; i++) {
            rc = measure(p->i2c_addr, &pressure, &temperature);
            if (rc) {
                return rc;
            }
            sum += pressure;
        }
        pressure = sum / ZERO_READINGS;
        if (pressure < SURFACE_MIN || pressure > SURFACE_MAX) {
            snprintk(resp, size, "Refused: %d mbar is not the air pressure", pressure / 10);
            return 0;
        }
        surface = pressure;
        snprintk(resp, size, "Surface: %d.%d mbar", pressure / 10, pressure % 10);
        return 0;
    }
    return -EINVAL;                           /* unknown command */
}

/* ================================================================== */
/* 3. REPLY: "39998,1982" -> pressure, depth, temperature             */
/* ================================================================== */

static int parse(const char *reply, float *out, size_t max)
{
    char *end;

    if (max < OUT_COUNT) {
        return -EBADMSG;
    }

    long pressure = strtol(reply, &end, 10);

    if (end == reply || *end != ',') {
        return -EBADMSG;
    }

    const char *second = end + 1;
    long temperature = strtol(second, &end, 10);

    if (end == second || *end != '\0') {
        return -EBADMSG;
    }

    out[OUT_PRESSURE] = pressure / 10.0f;                     /* mbar */
    /* 0.1 mbar = 10 Pa */
    out[OUT_DEPTH] = (pressure - surface) * 10.0f / (WATER_DENSITY * GRAVITY);
    out[OUT_TEMPERATURE] = temperature / 100.0f;
    return OUT_COUNT;
}

/* ================================================================== */
/* 4. CALIBRATION: "cal" command in the terminal                      */
/* ================================================================== */

/* The chip is calibrated at the factory: only the surface has to be set,
 * before a dive (lost when the probe is switched off). */
static const struct cal_step calibration_steps[] = {
    CAL_MESSAGE("Leave the probe IN THE AIR, at the surface."),
    CAL_MEASURE(3),
    CAL_COMMAND("Zero"),
    CAL_MEASURE(3),                     /* the depth should be close to 0 */
};

/* ================================================================== */
/* 5. PROFILE                                                         */
/* ================================================================== */

/* Measured quantities, in parse() order ("sensors" command) */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Pressure", "mbar" },             /* absolute, air included */
    { "Depth", "m" },
    { "Sensor temperature", "°C" },     /* inside the sensor, not a water probe */
};

const struct sensor_profile bar30_profile = {
    .name = "Bar30",
    .description = "Pressure, depth and sensor temperature (Blue Robotics Bar30, MS5837-30BA)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 0x76,
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .reply_ms = 0,                   /* not measured yet (about 45 ms expected) */
    .parse = parse,
    .cal_steps = calibration_steps,
    .n_cal_steps = ARRAY_SIZE(calibration_steps),
};
