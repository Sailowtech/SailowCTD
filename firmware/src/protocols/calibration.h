#ifndef CALIBRATION_H
#define CALIBRATION_H

#include <stddef.h>

/* Lit une ligne au clavier (avec écho et backspace). Retourne la longueur. */
size_t console_read_line(char *buf, size_t size);

/*
 * Commande "cal" : pour chaque capteur qui a des étapes de calibration
 * (cal_steps dans son profil), demande s'il faut le calibrer, puis déroule
 * les étapes une par une.
 */
void calibration_run(void);

#endif /* CALIBRATION_H */
