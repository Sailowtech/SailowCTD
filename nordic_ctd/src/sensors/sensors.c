#include "sensor_profile.h"

/* Ordre = identifiant du capteur stocké dans chaque enregistrement (0, 1, ...) */
const struct sensor_profile *const sensors[N_SENSORS] = {
    &rinko_ft_profile,   /* 0 : UART */
    &ezo_ec_profile,     /* 1 : I2C  */
};
