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
 * Étapes de calibration, décrites dans sensors/<capteur>.c (voir ezo.c).
 *   CAL_MESSAGE("texte")   affiche une consigne, attend Entrée (q = annuler)
 *   CAL_COMMAND("cmd")     envoie la commande au capteur et affiche sa réponse
 *   CAL_MEASURE(n)         affiche n mesures (1 par seconde) pour voir si c'est stable
 *   CAL_WAIT(s)            attend s secondes
 */
enum cal_step_type {
    CAL_STEP_MESSAGE,
    CAL_STEP_COMMAND,
    CAL_STEP_MEASURE,
    CAL_STEP_WAIT,
};

struct cal_step {
    enum cal_step_type type;
    const char *text;    /* MESSAGE : consigne, COMMAND : commande */
    uint32_t value;      /* MEASURE : nombre de mesures, WAIT : secondes */
};

#define CAL_MESSAGE(txt)   { .type = CAL_STEP_MESSAGE, .text = (txt) }
#define CAL_COMMAND(cmd)   { .type = CAL_STEP_COMMAND, .text = (cmd) }
#define CAL_MEASURE(n)     { .type = CAL_STEP_MEASURE, .value = (n) }
#define CAL_WAIT(s)        { .type = CAL_STEP_WAIT,    .value = (s) }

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

    /* Étapes de calibration (voir cal_step ci-dessus). NULL = pas de calibration. */
    const struct cal_step *cal_steps;
    uint8_t n_cal_steps;
};

extern const struct sensor_profile rinko_ft_profile;
extern const struct sensor_profile ezo_ec_profile;

/*
 * Table des capteurs acquis par "start".
 * Ordre = identifiant du capteur stocké dans chaque enregistrement (0, 1, ...).
 * Pour ajouter un capteur : extern ci-dessus, une ligne ici, N_SENSORS + 1,
 * et un thread d'acquisition de plus dans acquisition.c.
 */
#define N_SENSORS 2
static const struct sensor_profile *const sensors[N_SENSORS] = {
    [0] = &rinko_ft_profile,   /* UART */
    [1] = &ezo_ec_profile,     /* I2C  */
};

#endif /* SENSOR_PROFILE_H */
