#ifndef SENSOR_PROFILE_H
#define SENSOR_PROFILE_H

#include <stdint.h>
#include <stddef.h>

#define SENSOR_LINE_MAX 96   /* taille max d'une trame (requête ou réponse) */

enum sensor_bus {
    SENSOR_BUS_UART = 0,   /* défaut */
    SENSOR_BUS_I2C,
};

/*
 * Profil d'un capteur : tout ce qui lui est propre (trames, checksum,
 * conversion) est dans sensors/<capteur>.c.
 */
struct sensor_profile {
    const char *name;
    enum sensor_bus bus;
    uint16_t i2c_addr;          /* I2C : adresse 7 bits */
    uint32_t i2c_wait_ms;       /* I2C : délai avant lecture */
    const char *eol;            /* UART : fin de ligne de la réponse ("\r\n", "\r", "\n") */
    const char *acq_cmd;        /* commande envoyée à chaque mesure */
    uint32_t acq_period_ms;
    uint32_t acq_timeout_ms;    /* < acq_period_ms */

    /* UART, optionnel : construit la trame complète à envoyer (checksum, eol...).
     * Retourne sa longueur, 0 si trop longue. NULL = acq_cmd + eol. */
    size_t (*build_request)(const char *cmd, char *out, size_t size);

    /* Valide (checksum) et convertit la réponse brute, sans eol.
     * Remplit out[] avec les valeurs physiques (°C, µmol/L, ...).
     * Retourne le nombre de valeurs (>0) ou un code négatif. */
    int (*parse)(const char *line, float *out, size_t max);
};

extern const struct sensor_profile rinko_ft_profile;
extern const struct sensor_profile ezo_ec_profile;
extern const struct sensor_profile trilux_profile;

/* Table des capteurs acquis par "start" (sensors/sensors.c) */
#define N_SENSORS 2
static const struct sensor_profile *const sensors[N_SENSORS] = {
    [0] = &trilux_profile,   /* UART */
    [1] = &ezo_ec_profile,     /* I2C  */
};

#endif /* SENSOR_PROFILE_H */
