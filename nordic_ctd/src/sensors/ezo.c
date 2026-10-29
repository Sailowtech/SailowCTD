/*
 * Profil capteur : Atlas Scientific EZO-EC (conductivité), I2C (adresse 100).
 *
 * ENVOI     "R"
 * RÉPONSE   "3583,1935,1.88,1.002"
 *              |     |     |    └ densité de l'eau de mer (SG)
 *              |     |     └ salinité                     (PSU)
 *              |     └ solides dissous totaux             (ppm)
 *              └ conductivité                             (µS/cm)
 *
 * Pas de checksum, valeurs déjà en décimal : pas de conversion à faire.
 * (L'octet de statut I2C est enlevé par sensor_bus.c.)
 *
 * Réglage préalable de la sonde : K,10 (sonde K10) et C,0 (arrêt du mode continu).
 * Si tu désactives des sorties avec O,TDS,0 ou O,SG,0 : change OUT_COUNT.
 *
 * Pour un autre capteur : copier ce fichier, puis adapter les 3 parties :
 *   1. RÉGLAGES   2. RÉPONSE   3. PROFIL
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>

/* ================================================================== */
/* 1. RÉGLAGES                                                        */
/* ================================================================== */

/* Les valeurs que parse() donne à acquisition.c, dans l'ordre de la réponse */
#define OUT_CONDUCTIVITY   0
#define OUT_TDS            1
#define OUT_SALINITY       2
#define OUT_SG             3
#define OUT_COUNT          4

/* ================================================================== */
/* 2. RÉPONSE : "3583,1935,1.88,1.002" -> 4 nombres                   */
/* ================================================================== */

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

        if (count >= OUT_COUNT) {
            return -EBADMSG;              /* trop de valeurs */
        }
        out[count] = strtof(piece, &end); /* texte -> nombre décimal */
        if (end == piece || *end != '\0') {
            return -EBADMSG;              /* ce n'est pas un nombre */
        }
        count++;
    }
    return (count == OUT_COUNT) ? count : -EBADMSG;   /* pas assez de valeurs = erreur */
}

/* ================================================================== */
/* 3. PROFIL                                                          */
/* ================================================================== */

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 100,                 /* adresse par défaut de l'EZO-EC */
    .i2c_wait_ms = 600,              /* temps de mesure de la commande R */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .parse = parse,
};
