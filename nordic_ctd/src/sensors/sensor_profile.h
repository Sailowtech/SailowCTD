#ifndef SENSOR_PROFILE_H
#define SENSOR_PROFILE_H

#include <stdint.h>
#include <stdbool.h>
#include "../protocols/checksum.h"

/*
 * Description d'un champ de réponse (un "HEX" de la trame, ou un nombre décimal).
 * Valeur affichée = (brut - offset) / divisor, avec 'decimals' décimales.
 * Champs à zéro = valeurs par défaut (divisor 0 = 1, pas d'unité, pas de saturation).
 *
 * decimal = true : le champ est un nombre décimal ASCII ("672.0") affiché tel quel ;
 * hex_digits, divisor, offset et saturations sont alors ignorés.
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
    bool decimal;                /* true = décimal ASCII au lieu d'hexadécimal */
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
    bool reply_has_name;             /* true : la réponse commence par le nom de la commande */
    const char *acq_cmd;             /* commande envoyée à chaque mesure (doit être dans cmds) */
    uint32_t acq_period_ms;          /* période entre deux mesures */
    uint32_t acq_timeout_ms;         /* attente max de la réponse (< acq_period_ms) */
    const struct sensor_cmd *cmds;
    uint8_t n_cmds;
};

/* Défini par le fichier sensors/<CONFIG_CTD_SENSOR>.c compilé */
extern const struct sensor_profile *const active_sensor;

#endif /* SENSOR_PROFILE_H */
