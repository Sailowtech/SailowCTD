#ifndef SENSOR_PROFILE_H
#define SENSOR_PROFILE_H

#include <stdint.h>
#include "../protocols/checksum.h"

/*
 * Description d'un champ de réponse (un "HEX" de la trame).
 * Valeur affichée = (brut - offset) / divisor, avec 'decimals' décimales.
 * Champs à zéro = valeurs par défaut (divisor 0 = 1, pas d'unité, pas de saturation).
 */
struct sensor_field {
    const char *label;
    uint8_t hex_digits;          /* nombre de caractères hex du champ */
    uint32_t divisor;
    int32_t offset;
    uint8_t decimals;            /* 0 à 9 */
    const char *unit;
    uint32_t sat_low;            /* valeur brute de saturation basse */
    const char *sat_low_txt;     /* NULL = pas de saturation basse */
    uint32_t sat_high;
    const char *sat_high_txt;    /* NULL = pas de saturation haute */
};

/* Une commande et la liste ordonnée des champs de sa réponse */
struct sensor_cmd {
    const char *name;
    const struct sensor_field *fields;
    uint8_t n_fields;
};

/* Profil complet d'un capteur */
struct sensor_profile {
    const char *name;
    const char *eol;                 /* fin de ligne : "\r\n", "\r" ou "\n" */
    enum checksum_type checksum;     /* CHECKSUM_NONE si le capteur n'en utilise pas */
    const struct sensor_cmd *cmds;
    uint8_t n_cmds;
};

/* Défini par le fichier sensors/<CONFIG_CTD_SENSOR>.c compilé */
extern const struct sensor_profile *const active_sensor;

#endif /* SENSOR_PROFILE_H */
