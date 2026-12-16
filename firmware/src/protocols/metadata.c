/*
 * metadata.c - Position and note of the next acquisition (see metadata.h)
 */
#include "metadata.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>

#include "../storage/ctd_storage.h"

#define DEG_SCALE  10000000          /* 1e-7 degree: about 1 cm, fits in int32 */

/* Pending metadata: set by "pos" / "note" (USB or BLE thread), written and
 * cleared by metadata_write() (the thread that runs "start"). */
static K_MUTEX_DEFINE(meta_lock);
static bool    pos_set;
static int32_t lat_e7, lon_e7;
static char    note[METADATA_NOTE_MAX + 1];   /* "" = no note */

/* Reads a decimal number of degrees ("46.5191", "-6.6", "7") at *p into
 * 1e-7 degree, and moves *p past it. Digits after the 7th decimal are
 * ignored. -EINVAL if it is not a number or is outside +/- max_deg. */
static int parse_degrees(const char **p, int32_t max_deg, int32_t *out)
{
    const char *s = *p;
    bool neg = false;
    int64_t whole = 0, frac = 0;
    int n_whole = 0, n_frac = 0;

    while (*s == ' ') {
        s++;
    }
    if (*s == '-' || *s == '+') {
        neg = (*s == '-');
        s++;
    }
    for (; *s >= '0' && *s <= '9'; s++, n_whole++) {
        if (whole <= max_deg) {
            whole = whole * 10 + (*s - '0');
        }
    }
    if (*s == '.') {
        for (s++; *s >= '0' && *s <= '9'; s++) {
            if (n_frac < 7) {
                frac = frac * 10 + (*s - '0');
                n_frac++;
            }
        }
    }
    if (n_whole + n_frac == 0 || (*s != ' ' && *s != '\0')) {
        return -EINVAL;
    }
    for (int i = n_frac; i < 7; i++) {
        frac *= 10;
    }

    int64_t v = whole * DEG_SCALE + frac;

    if (v > (int64_t)max_deg * DEG_SCALE) {
        return -EINVAL;
    }
    *out = (int32_t)(neg ? -v : v);
    *p = s;
    return 0;
}

/* Writes 1e-7 degrees as "-6.6323000" into buf */
static void format_degrees(char *buf, size_t size, int32_t v)
{
    uint32_t a = (v < 0) ? -(uint32_t)v : (uint32_t)v;

    snprintk(buf, size, "%s%u.%07u", (v < 0) ? "-" : "", a / DEG_SCALE, a % DEG_SCALE);
}

static const char *skip_spaces(const char *s)
{
    while (*s == ' ') {
        s++;
    }
    return s;
}

int metadata_pos_command(const char *arg, void (*out)(const char *fmt, ...))
{
    const char *p = skip_spaces(arg);
    int rc = 0;

    k_mutex_lock(&meta_lock, K_FOREVER);
    if (strcmp(p, "clear") == 0) {
        pos_set = false;
    } else if (*p != '\0') {
        int32_t lat, lon;

        if (parse_degrees(&p, 90, &lat) == 0 && parse_degrees(&p, 180, &lon) == 0
            && *skip_spaces(p) == '\0') {
            lat_e7 = lat;
            lon_e7 = lon;
            pos_set = true;
        } else {
            rc = -EINVAL;
        }
    }

    if (rc) {
        out("! pos: usage: pos <latitude> <longitude> (decimal degrees, "
            "e.g. pos 46.5191 6.6323), or pos clear\n");
    } else if (pos_set) {
        char lat[16], lon[16];   /* one line in a single out(): one BLE packet */

        format_degrees(lat, sizeof(lat), lat_e7);
        format_degrees(lon, sizeof(lon), lon_e7);
        out("Position: %s %s (written at the next start)\n", lat, lon);
    } else {
        out("Position: none\n");
    }
    k_mutex_unlock(&meta_lock);
    return rc;
}

int metadata_note_command(const char *arg, void (*out)(const char *fmt, ...))
{
    const char *p = skip_spaces(arg);
    size_t len = strlen(p);
    int rc = 0;

    while (len > 0 && p[len - 1] == ' ') {
        len--;
    }

    k_mutex_lock(&meta_lock, K_FOREVER);
    if (len == 5 && strncmp(p, "clear", 5) == 0) {
        note[0] = '\0';
    } else if (len > METADATA_NOTE_MAX) {
        rc = -E2BIG;
    } else if (len > 0) {
        memcpy(note, p, len);
        note[len] = '\0';
    }

    if (rc) {
        out("! note: too long (%u bytes, max %u; an accented letter counts 2)\n",
            (unsigned int)len, METADATA_NOTE_MAX);
    } else if (note[0]) {
        out("Note: %s (written at the next start)\n", note);
    } else {
        out("Note: none\n");
    }
    k_mutex_unlock(&meta_lock);
    return rc;
}

void metadata_write(uint32_t t_ms, uint32_t duration_s)
{
    int err = ctd_storage_write(CTD_ID_START, t_ms, (int32_t)duration_s);

    k_mutex_lock(&meta_lock, K_FOREVER);
    if (pos_set) {
        err = err ? err : ctd_storage_write(CTD_ID_LAT, t_ms, lat_e7);
        err = err ? err : ctd_storage_write(CTD_ID_LON, t_ms, lon_e7);
    }
    for (size_t i = 0, len = strlen(note); i < len && !err; i += 4) {
        int32_t chunk = 0;      /* the last one padded with 0 */

        memcpy(&chunk, &note[i], MIN(4, len - i));
        err = ctd_storage_write(CTD_ID_NOTE, t_ms, chunk);
    }
    /* used once: never carried over to the next acquisition */
    pos_set = false;
    note[0] = '\0';
    k_mutex_unlock(&meta_lock);

    if (err && err != -ENODEV) {
        printk("! metadata: SD write error %d\n", err);
    }
}
