/*
 * Profil capteur : Atlas Scientific EZO-EC (conductivité), en mode UART.
 * (Version I2C : ezo.c)
 *
 * Passage du circuit en UART : "tx 1 Baud,9600" en I2C, ou PGND relié à TX
 * à la mise sous tension (LED verte = UART, bleue = I2C).
 *
 * ENVOI     "R\r"
 * RÉPONSE   "3583,1935,1.88,1.002\r"   puis   "*OK\r"
 *              |     |     |    └ densité de l'eau de mer (SG)
 *              |     |     └ salinité                     (PSU)
 *              |     └ solides dissous totaux             (ppm)
 *              └ conductivité                             (µS/cm)
 *
 * Seule la 1re ligne est lue ; le "*OK" qui suit est jeté à la requête suivante.
 * Les lignes "*..." (*OK, *ER, *RE, *WA...) ne sont pas des mesures : rejetées.
 *
 * Réglage préalable du circuit (une seule fois, il le garde en mémoire) :
 *   tx 1 C,0     arrête le mode continu (sinon 1 mesure/s non demandée)
 *   tx 1 K,10    sonde K10
 *
 * Câblage (3,3 V), selon .bus :
 *   GPIO_UART : TX de l'EZO -> GPIO_2 (P1.12), RX de l'EZO -> GPIO_1 (P1.03)
 *   UART_A    : TX de l'EZO -> RXA, RX de l'EZO -> TXA (CONN_UART1)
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

    if (reply[0] == '*') {
        return -EAGAIN;                   /* *OK, *ER... : pas une mesure */
    }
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
 * Mêmes étapes que ezo.c. En UART, chaque commande Cal,... répond "*OK"
 * (ou "*ER" si elle est refusée) : c'est ce qui s'affiche.
 */

/* Tes solutions étalon, en µS/cm (à adapter à ce que tu as vraiment) */
#define LOW_SOLUTION_USCM    "12880"
#define HIGH_SOLUTION_USCM   "80000"

static const struct cal_step calibration_steps[] = {
    CAL_COMMAND("C,0"),                 /* au cas où : pas de mode continu */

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

const struct sensor_profile ezo_ec_uart_profile = {
    .name = "EZO-EC",
    .description = "Conductivité, salinité, TDS et densité (Atlas Scientific EZO-EC, sonde K10)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_GPIO_UART,     /* GPIO_1 = TX, GPIO_2 = RX ; ou SENSOR_BUS_UART_A (CONN_UART1) */
    .baud = 9600,                    /* vitesse par défaut de l'EZO */
    .eol = "\r",
    .acq_cmd = "R",
    .acq_period_ms = 1000,
    .acq_timeout_ms = 900,           /* R prend ~600 ms ; < acq_period_ms */
    .build_request = NULL,           /* "R" + "\r" */
    .parse = parse,
    .cal_steps = calibration_steps,
    .n_cal_steps = ARRAY_SIZE(calibration_steps),
};
