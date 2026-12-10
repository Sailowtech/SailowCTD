/*
 * Profil capteur : RINKO FT (ARO-FT), UART.
 *
 * ENVOI     "stdo,CS,\r\n"
 * RÉPONSE   "stdo,TTTT,DDDD,CS,\r\n"
 *             |     |     |    └ checksum        (2 caractères hexadécimaux)
 *             |     |     └ oxygène brut        (4 caractères hexadécimaux)
 *             |     └ température brute         (4 caractères hexadécimaux)
 *             └ nom de la commande
 *
 * Pour un autre capteur : copier ce fichier, puis adapter les 6 parties :
 *   1. RÉGLAGES   2. CHECKSUM   3. REQUÊTE   4. RÉPONSE   5. CALIBRATION   6. PROFIL
 */
#include "sensor_profile.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>
#include <zephyr/sys/printk.h>

/* ================================================================== */
/* 1. RÉGLAGES : tout ce qu'on peut vouloir changer                   */
/* ================================================================== */

/* Conversion : température [°C] = TTTT / 1000 - 5 */
#define TEMP_RAW_PER_DEGREE   1000.0f
#define TEMP_OFFSET_DEGREES   5.0f

/* Conversion : oxygène [µmol/L] = DDDD / 100 */
#define OXYGEN_RAW_PER_UNIT   100.0f

/* Les valeurs que parse() donne à acquisition.c, dans cet ordre */
#define OUT_TEMPERATURE       0
#define OUT_OXYGEN            1
#define OUT_COUNT             2

/* ================================================================== */
/* 2. CHECKSUM : on additionne les caractères, puis on inverse les bits */
/* ================================================================== */

static uint8_t checksum(const char *text, size_t length)
{
    uint8_t sum = 0;                  /* uint8_t : repart de 0 après 255 */

    for (size_t i = 0; i < length; i++) {
        sum += text[i];
    }
    return ~sum;                      /* ~ inverse tous les bits */
}

/* ================================================================== */
/* 3. REQUÊTE : "commande,CS,\r\n"                                    */
/* ================================================================== */

static size_t build_request(const char *cmd, char *out, size_t size)
{
    /* Étape 1 : "stdo," */
    int length = snprintk(out, size, "%s,", cmd);

    if (length < 0 || (size_t)length + 5 > size) {   /* 5 = "CS,\r\n" */
        return 0;
    }

    /* Étape 2 : checksum de "stdo," */
    uint8_t cs = checksum(out, length);

    /* Étape 3 : "stdo,CS,\r\n"  (%02X = 2 caractères hexadécimaux) */
    length += snprintk(out + length, size - length, "%02X,\r\n", cs);
    return length;
}

/* ================================================================== */
/* 4. RÉPONSE : vérifier le checksum, puis convertir                  */
/* ================================================================== */

/* "1A2B" -> 6699. Retourne false si ce n'est pas 4 caractères hexadécimaux. */
static bool read_hex4(const char *text, uint32_t *value)
{
    char *end;

    if (strlen(text) != 4) {
        return false;
    }
    *value = strtoul(text, &end, 16);     /* 16 = hexadécimal */
    return *end == '\0';
}

/* reply = "stdo,TTTT,DDDD,CS,"  (sans \r\n) */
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

    /* --- Étape 1 : le checksum reçu est-il le bon ? ----------------- */
    /* La réponse finit par ",CS," : on isole les 2 caractères CS */
    char received_text[3] = { reply[length - 3], reply[length - 2], '\0' };
    char *end;
    long received = strtol(received_text, &end, 16);

    if (reply[length - 4] != ',' || reply[length - 1] != ',' || *end != '\0') {
        return -EBADMSG;
    }
    /* Le checksum couvre tout ce qui le précède (virgule comprise) */
    if (checksum(reply, length - 3) != received) {
        return -EBADMSG;
    }

    /* --- Étape 2 : couper en morceaux  "stdo" / "TTTT" / "DDDD" ----- */
    memcpy(text, reply, length - 4);      /* on enlève ",CS," */
    text[length - 4] = '\0';

    char *save;
    char *name        = strtok_r(text, ",", &save);
    char *temp_text   = strtok_r(NULL, ",", &save);
    char *oxygen_text = strtok_r(NULL, ",", &save);
    char *too_much    = strtok_r(NULL, ",", &save);   /* doit rester vide */

    if (!name || !temp_text || !oxygen_text || too_much) {
        return -EBADMSG;
    }

    /* --- Étape 3 : hexadécimal -> nombre -> valeur physique --------- */
    uint32_t temp_raw, oxygen_raw;

    if (!read_hex4(temp_text, &temp_raw) || !read_hex4(oxygen_text, &oxygen_raw)) {
        return -EBADMSG;
    }
    out[OUT_TEMPERATURE] = temp_raw / TEMP_RAW_PER_DEGREE - TEMP_OFFSET_DEGREES;
    out[OUT_OXYGEN]      = oxygen_raw / OXYGEN_RAW_PER_UNIT;
    return OUT_COUNT;
}

/* ================================================================== */
/* 5. CALIBRATION : pas encore définie                                */
/* ================================================================== */
/*
 * Les commandes de calibration du RINKO FT sont à prendre dans son manuel.
 * Pour en ajouter : décommenter ce modèle, remplacer les commandes, ajouter
 * #include <zephyr/sys/util.h> et les 2 lignes .cal_steps / .n_cal_steps
 * dans le profil. Le checksum est ajouté tout seul par build_request().
 *
 * static const struct cal_step calibration_steps[] = {
 *     CAL_MESSAGE("Plonge la sonde dans l'eau sans oxygene (0 %)."),
 *     CAL_WAIT(60),
 *     CAL_MEASURE(5),
 *     CAL_COMMAND("<commande du manuel>"),
 *     CAL_MESSAGE("Place la sonde dans l'air sature en oxygene (100 %)."),
 *     CAL_WAIT(60),
 *     CAL_MEASURE(5),
 *     CAL_COMMAND("<commande du manuel>"),
 * };
 */

/* ================================================================== */
/* 6. PROFIL                                                          */
/* ================================================================== */

/* Grandeurs mesurées, dans l'ordre de parse() (commande "sensors") */
static const struct sensor_field fields[OUT_COUNT] = {
    { "Température", "°C" },
    { "Oxygène dissous", "µmol/L" },
};

const struct sensor_profile rinko_ft_profile = {
    .name = "RINKO FT",
    .description = "Oxygène dissous et température (JFE Advantech RINKO FT)",
    .fields = fields,
    .n_fields = OUT_COUNT,
    .bus = SENSOR_BUS_RS232,         /* connecteur RS232_OUTPUT1 (MAX3232) */
    .baud = 38400,
    .eol = "\r\n",
    .acq_cmd = "stdo",
    .acq_period_ms = 1000,           /* le capteur mesure ~1 fois par seconde */
    .acq_timeout_ms = 900,           /* < acq_period_ms */
    .build_request = build_request,
    .parse = parse,
};
