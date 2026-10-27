/*
 * Profil capteur : RINKO FT (ARO-FT), UART.
 * Requête : "stdo,CS,\r\n"   Réponse : "tdo,TTTT,DDDD,CS,\r\n"
 * CS = ~(somme des octets) & 0xFF, en 2 caractères hex, calculé sur "stdo," / "tdo,TTTT,DDDD,".
 *
 * Pour un autre capteur : copier ce fichier et adapter build_request() / parse().
 */
#include "sensor_profile.h"

#include <string.h>
#include <errno.h>
#include <stdbool.h>

/* --- Checksum ---------------------------------------------------------- */

static uint8_t checksum(const char *data, size_t len)
{
    uint32_t acc = 0;

    for (size_t i = 0; i < len; i++) {
        acc += (uint8_t)data[i];
    }
    return (uint8_t)(~acc & 0xFF);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* "1A2B" (exactement 4 caractères hex) -> entier */
static bool hex4(const char *s, uint32_t *out)
{
    uint32_t v = 0;

    if (strlen(s) != 4) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        int d = hex_digit(s[i]);

        if (d < 0) {
            return false;
        }
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return true;
}

/* --- Requête : "cmd,CS,\r\n" ------------------------------------------- */

static size_t build_request(const char *cmd, char *out, size_t size)
{
    static const char hexdig[] = "0123456789ABCDEF";
    size_t n = strlen(cmd);

    if (n + 6 > size) {                 /* ",CS," + "\r\n" */
        return 0;
    }
    memcpy(out, cmd, n);
    out[n++] = ',';
    uint8_t cs = checksum(out, n);      /* couvre "cmd," */
    out[n++] = hexdig[cs >> 4];
    out[n++] = hexdig[cs & 0x0F];
    out[n++] = ',';
    out[n++] = '\r';
    out[n++] = '\n';
    return n;
}

/* --- Réponse : "tdo,TTTT,DDDD,CS," -> {température, O2} ---------------- */
/*
 * Temp [°C]     = TTTT/1000 - 5   (0000 : < -5 ; FFFF : > 40)
 * DO [µmol/L]   = DDDD/100        (FFFF : > 425)
 * Les valeurs saturées sont converties telles quelles.
 */
static int parse(const char *raw, float *out, size_t max)
{
    char line[SENSOR_LINE_MAX];
    size_t len = strlen(raw);

    if (max < 2) {
        return -ENOMEM;
    }
    if (len < 4 || len >= sizeof(line) || raw[len - 1] != ',' || raw[len - 4] != ',') {
        return -EBADMSG;
    }

    int hi = hex_digit(raw[len - 3]);
    int lo = hex_digit(raw[len - 2]);

    if (hi < 0 || lo < 0 || checksum(raw, len - 3) != (uint8_t)((hi << 4) | lo)) {
        return -EBADMSG;
    }

    memcpy(line, raw, len - 4);         /* retire ",CS," */
    line[len - 4] = '\0';

    char *save;
    char *name = strtok_r(line, ",", &save);
    char *t = strtok_r(NULL, ",", &save);
    char *d = strtok_r(NULL, ",", &save);
    uint32_t traw, draw;

    if (!name || (strcmp(name, "tdo") != 0 && strcmp(name, "stdo") != 0) ||
        !t || !d || strtok_r(NULL, ",", &save) ||
        !hex4(t, &traw) || !hex4(d, &draw)) {
        return -EBADMSG;
    }

    out[0] = ((int32_t)traw - 5000) / 1000.0f;   /* Temp, °C */
    out[1] = draw / 100.0f;                      /* DO, µmol/L */
    return 2;
}

const struct sensor_profile rinko_ft_profile = {
    .name = "RINKO FT",
    .bus = SENSOR_BUS_UART,
    .eol = "\r\n",
    .acq_cmd = "stdo",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,
    .build_request = build_request,
    .parse = parse,
};
