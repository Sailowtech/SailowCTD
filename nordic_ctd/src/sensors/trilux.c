/*
 * Profil capteur : Chelsea TriLux (fluoromètre 3 canaux), UART RS232 ASCII.
 *
 * Le TriLux mesure en continu dès la mise sous tension (1 Hz par défaut, 9600 8N1)
 * et envoie, sans requête :  "012.31, 006.10, 004.32\r\n"   (Ch0, Ch1, Ch2)
 * Pas de checksum, pas de nom de commande.
 *
 * Profil "écoute seule" : acq_cmd vide + pas de build_request -> sensor_bus.c
 * n'envoie rien, vide le buffer et attend la ligne suivante.
 *
 * Canaux selon la référence (à adapter au capteur réel) :
 *   2125-022 : Chl-a, R-phycoérythrine, phycocyanine
 *   2125-050 : Chl-a, néphélomètre,     R-phycoérythrine
 *   2125-051 : Chl-a, néphélomètre,     phycocyanine
 * Unités : Chl-a en ug/L, néphélomètre en FTU, phycobilines en ug/L équiv. Chl-a.
 */
#include "sensor_profile.h"

#include <string.h>
#include <errno.h>
#include <stdbool.h>

#define N_VALUES 3

/*
 * "012.31" ou "-000.563" -> float. Format imposé : signe optionnel, exactement
 * 3 chiffres avant le point, 1 à 3 chiffres après. Ça rejette les lignes
 * tronquées au début (buffer vidé en plein milieu d'une trame).
 */
static bool parse_value(char *s, float *out)
{
    bool neg = false;
    int nint = 0, nfrac = 0;
    uint32_t mant = 0, div = 1;

    while (*s == ' ') {
        s++;
    }
    size_t l = strlen(s);

    while (l > 0 && s[l - 1] == ' ') {
        s[--l] = '\0';
    }

    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }

    for (; *s >= '0' && *s <= '9'; s++) {
        mant = mant * 10 + (uint32_t)(*s - '0');
        nint++;
    }
    if (nint != 3 || *s != '.') {
        return false;
    }
    for (s++; *s >= '0' && *s <= '9'; s++) {
        mant = mant * 10 + (uint32_t)(*s - '0');
        div *= 10;
        nfrac++;
    }
    if (*s != '\0' || nfrac < 1 || nfrac > 3) {
        return false;
    }

    float v = (float)mant / (float)div;

    *out = neg ? -v : v;
    return true;
}

/* "012.31, 006.10, 004.32" -> {Ch0, Ch1, Ch2} */
static int parse(const char *raw, float *out, size_t max)
{
    char line[SENSOR_LINE_MAX];
    char *save;
    int n = 0;

    if (max < N_VALUES) {
        return -ENOMEM;
    }
    if (strlen(raw) >= sizeof(line)) {
        return -EBADMSG;
    }
    strcpy(line, raw);

    for (char *t = strtok_r(line, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
        if (n >= N_VALUES || !parse_value(t, &out[n])) {
            return -EBADMSG;
        }
        n++;
    }
    return (n == N_VALUES) ? n : -EBADMSG;
}

const struct sensor_profile trilux_profile = {
    .name = "TriLux",
    .bus = SENSOR_BUS_UART,
    .eol = "\r\n",
    .acq_cmd = "",                 /* écoute seule : rien n'est envoyé */
    .acq_period_ms = 3000,         /* le capteur sort 1 ligne/s ; on en garde 1 sur 2 */
    .acq_timeout_ms = 2500,        /* > 1 s : on attend la prochaine ligne complète */
    .build_request = NULL,
    .parse = parse,
};
