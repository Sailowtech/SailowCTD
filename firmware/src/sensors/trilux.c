/*
 * Profil capteur : Chelsea TriLux (fluoromètre 3 canaux), UART RS232, 9600 8N1.
 *
 * Le TriLux mesure en continu et envoie une ligne par seconde, sans qu'on
 * lui demande rien (« écoute seule ») :
 *
 * RÉPONSE   "012.31, 006.10, 004.32\r\n"
 *              |       |       └ canal 2
 *              |       └ canal 1
 *              └ canal 0
 *
 * Pas de checksum, valeurs déjà en décimal : pas de conversion à faire.
 *
 * Canaux selon la référence du capteur (à adapter) :
 *   2125-022 : Chl-a, R-phycoérythrine, phycocyanine
 *   2125-050 : Chl-a, néphélomètre,     R-phycoérythrine
 *   2125-051 : Chl-a, néphélomètre,     phycocyanine
 * Unités : Chl-a en ug/L, néphélomètre en FTU, phycobilines en ug/L équiv. Chl-a.
 *
 * Pour un autre capteur : copier ce fichier, puis adapter les 3 parties :
 *   1. RÉGLAGES   2. RÉPONSE   3. PROFIL
 */
#include "sensor_profile.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>

/* ================================================================== */
/* 1. RÉGLAGES                                                        */
/* ================================================================== */

/* Les valeurs que parse() donne à acquisition.c, dans l'ordre de la ligne */
#define OUT_CHANNEL_0   0
#define OUT_CHANNEL_1   1
#define OUT_CHANNEL_2   2
#define OUT_COUNT       3

/* Une valeur complète a toujours 3 chiffres avant le point : "012.31" */
#define DIGITS_BEFORE_POINT   3

/* ================================================================== */
/* 2. RÉPONSE : "012.31, 006.10, 004.32" -> 3 nombres                 */
/* ================================================================== */

/*
 * Si on commence à écouter au milieu d'une ligne, la première valeur est
 * coupée ("2.31" au lieu de "012.31"). On la reconnaît car elle n'a pas
 * 3 chiffres avant le point : on rejette alors toute la ligne.
 */
static bool is_complete_value(const char *text)
{
    while (*text == ' ') {
        text++;                           /* saute les espaces */
    }
    if (*text == '-' || *text == '+') {
        text++;                           /* saute le signe */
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
    strcpy(text, reply);                  /* strtok_r modifie le texte : on travaille sur une copie */

    /* On découpe à chaque virgule et on convertit chaque morceau */
    char *save;

    for (char *piece = strtok_r(text, ",", &save); piece; piece = strtok_r(NULL, ",", &save)) {
        char *end;

        if (count >= OUT_COUNT || !is_complete_value(piece)) {
            return -EBADMSG;              /* trop de valeurs, ou valeur coupée */
        }
        out[count] = strtof(piece, &end); /* texte -> nombre décimal (ignore les espaces) */
        while (*end == ' ') {
            end++;                        /* espaces après le nombre : autorisés */
        }
        if (*end != '\0') {
            return -EBADMSG;              /* caractères en trop */
        }
        count++;
    }
    return (count == OUT_COUNT) ? count : -EBADMSG;   /* pas assez de valeurs = erreur */
}

/* ================================================================== */
/* 3. PROFIL                                                          */
/* ================================================================== */

/* Pas de calibration par la liaison série : .cal_steps reste vide (NULL).
 * Même principe que ezo.c si besoin : CAL_MESSAGE / CAL_MEASURE / CAL_WAIT. */

/* Grandeurs mesurées, dans l'ordre de parse() (commande "sensors") */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Canal 0 (Chl-a)", "µg/L" },
    { "Canal 1", "" },
    { "Canal 2", "" },
};

const struct sensor_profile trilux_profile = {
    .name = "TriLux",
    .description = "Fluorimètre 3 canaux (Chelsea TriLux) : chlorophylle a et phycobilines / turbidité",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_UART_A,        /* RS-232 : passer par un MAX3232 externe, ou RS232 si libre */
    .baud = 9600,
    .eol = "\r\n",
    .acq_cmd = "",                   /* écoute seule : rien n'est envoyé */
    .acq_period_ms = 3000,           /* le capteur sort 1 ligne/s ; on en garde 1 sur 3 */
    .acq_timeout_ms = 2500,          /* > 1 s : on attend la prochaine ligne complète */
    .build_request = NULL,
    .parse = parse,
};
