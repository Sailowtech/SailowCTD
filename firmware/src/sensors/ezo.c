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
 * Pour un autre capteur : copier ce fichier, puis adapter les 4 parties :
 *   1. RÉGLAGES   2. RÉPONSE   3. CALIBRATION   4. PROFIL
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <zephyr/sys/util.h>      /* ARRAY_SIZE */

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
/* 3. CALIBRATION : commande "cal" dans le terminal                   */
/* ================================================================== */
/*
 * Chaque ligne est une étape, exécutée dans l'ordre :
 *   CAL_MESSAGE("...")  affiche une consigne et attend Entrée (q = annuler)
 *   CAL_COMMAND("...")  envoie la commande à la sonde et affiche sa réponse
 *   CAL_MEASURE(n)      affiche n mesures (1 par seconde) pour voir si c'est stable
 *   CAL_WAIT(s)         attend s secondes
 *
 * Commandes EZO-EC utilisées :
 *   Cal,clear        efface l'ancienne calibration
 *   Cal,dry          point "sec" (sonde à l'air, propre et sèche)
 *   Cal,low,<n>      point bas  : <n> = conductivité de la solution, en µS/cm
 *   Cal,high,<n>     point haut : <n> = conductivité de la solution, en µS/cm
 *   Cal,?            affiche l'état ("?CAL,2" = 2 points + sec)
 */

/* Tes solutions étalon, en µS/cm (à adapter à ce que tu as vraiment) */
#define LOW_SOLUTION_USCM    "12880"
#define HIGH_SOLUTION_USCM   "80000"

static const struct cal_step calibration_steps[] = {
    /* --- Point sec ---------------------------------------------------- */
    CAL_MESSAGE("Sonde K10 branchee. Rince-la a l'eau distillee, seche-la et laisse-la A L'AIR."),
    CAL_COMMAND("Cal,clear"),
    CAL_MEASURE(3),
    CAL_COMMAND("Cal,dry"),

    /* --- Point bas ---------------------------------------------------- */
    CAL_MESSAGE("Plonge la sonde dans la solution BASSE (" LOW_SOLUTION_USCM " uS/cm)."),
    CAL_WAIT(30),                       /* laisse la mesure se stabiliser */
    CAL_MEASURE(5),                     /* regarde si les valeurs sont stables */
    CAL_COMMAND("Cal,low," LOW_SOLUTION_USCM),

    /* --- Point haut --------------------------------------------------- */
    CAL_MESSAGE("Rince la sonde, puis plonge-la dans la solution HAUTE (" HIGH_SOLUTION_USCM " uS/cm)."),
    CAL_WAIT(30),
    CAL_MEASURE(5),
    CAL_COMMAND("Cal,high," HIGH_SOLUTION_USCM),

    /* --- Vérification ------------------------------------------------- */
    CAL_COMMAND("Cal,?"),               /* doit répondre ?CAL,2 */
    CAL_MESSAGE("Termine. Rince la sonde."),
};

/* ================================================================== */
/* 4. PROFIL                                                          */
/* ================================================================== */

/* Grandeurs mesurées, dans l'ordre de parse() (commande "sensors") */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Conductivité", "µS/cm" },
    { "TDS", "ppm" },
    { "Salinité", "PSU" },
    { "Densité", "SG" },
};

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .description = "Conductivité, salinité, TDS et densité (Atlas Scientific EZO-EC, sonde K10)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 100,                 /* adresse par défaut de l'EZO-EC */
    .i2c_wait_ms = 600,              /* temps de mesure de la commande R */
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .parse = parse,
    .cal_steps = calibration_steps,
    .n_cal_steps = ARRAY_SIZE(calibration_steps),
};
