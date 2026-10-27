/*
 * Profil capteur : Atlas Scientific EZO-EC (conductivité), I2C (adresse 100), ASCII.
 * Commande "R" -> "EC,TDS,Sal,SG" (décimal ASCII, sans checksum, sans nom de commande).
 * L'octet de statut I2C est géré par sensor_bus.c.
 *
 * Réglage préalable de la sonde : K,10 (sonde K10), C,0 (arrêt du mode continu).
 * Si tu désactives des sorties (O,TDS,0 / O,SG,0), adapte N_VALUES.
 */
#include "sensor_profile.h"

#include <string.h>
#include <errno.h>
#include <stdbool.h>

#define N_VALUES 4   /* EC [uS/cm], TDS [ppm], Sal [PSU], SG */

/* Décimal ASCII ("-12.34") -> float, sans strtof. 9 chiffres max. */
static bool dec_to_float(const char *s, float *out)
{
    bool neg = false, frac = false;
    int ndig = 0;
    uint32_t mant = 0, div = 1;

    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }
    for (; *s; s++) {
        if (*s == '.' && !frac) {
            frac = true;
            continue;
        }
        if (*s < '0' || *s > '9' || ndig >= 9) {
            return false;
        }
        mant = mant * 10 + (uint32_t)(*s - '0');
        if (frac) {
            div *= 10;
        }
        ndig++;
    }
    if (ndig == 0) {
        return false;
    }
    float v = (float)mant / (float)div;

    *out = neg ? -v : v;
    return true;
}

static int parse(const char *raw, float *out, size_t max)
{
    char line[SENSOR_LINE_MAX];
    char *save;
    int n = 0;

    if (max < N_VALUES || strlen(raw) >= sizeof(line)) {
        return -EBADMSG;
    }
    strcpy(line, raw);

    for (char *t = strtok_r(line, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
        if (n >= N_VALUES || !dec_to_float(t, &out[n])) {
            return -EBADMSG;
        }
        n++;
    }
    return (n == N_VALUES) ? n : -EBADMSG;
}

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 100,
    .i2c_wait_ms = 600,            /* temps de conversion de R */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,
    .parse = parse,
};
