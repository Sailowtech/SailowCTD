#ifndef CONVERSION_H
#define CONVERSION_H

#include "sensor_profile.h"

/*
 * Convertit et affiche une réponse déjà validée par protocol_read_line(),
 * ex. "tdo,1A2B,0FA0" (sans checksum ni fin de ligne).
 * Retrouve la commande dans le profil p et convertit chaque champ.
 */
#include <stddef.h>

/* Remplit out[] avec la valeur de chaque champ (max valeurs).
 * Retourne le nombre de champs (>0), 0 si erreur. */
int conversion_parse_response(const struct sensor_profile *p, const char *line,
                              float *out, size_t max);

#endif /* CONVERSION_H */
