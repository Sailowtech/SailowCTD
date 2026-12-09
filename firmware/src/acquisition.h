#ifndef ACQUISITION_H
#define ACQUISITION_H

#include <stdbool.h>
#include <stdint.h>

#define ACQ_DEFAULT_S  10       /* durée d'une acquisition si on n'en donne pas */
#define ACQ_MAX_S      86400    /* 24 h */

/* Démarre les threads d'acquisition et de stockage. */
void acquisition_start(void);

/*
 * Lance une acquisition de duration_s secondes sur tous les capteurs
 * (0 = ACQ_DEFAULT_S). 0 si OK, -EBUSY si une acquisition est déjà en
 * cours, -EINVAL si la durée dépasse ACQ_MAX_S.
 */
int acquisition_trigger(uint32_t duration_s);

/* Commande texte "start [secondes]" (arg = ce qui suit "start").
 * Affiche le résultat sur la console et retourne celui d'acquisition_trigger(). */
int acquisition_command(const char *arg);

/* Arrête l'acquisition en cours (sans effet s'il n'y en a pas). */
void acquisition_stop(void);

/* true tant qu'au moins un capteur est en acquisition. */
bool acquisition_running(void);

#endif
