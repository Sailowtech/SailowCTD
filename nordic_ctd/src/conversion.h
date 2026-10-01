#ifndef CONVERSION_H
#define CONVERSION_H

#include <stdint.h>
#include <stdbool.h>

/* Température physique : T[°C] = TTTT/1000 - 5 (affichage via printk) */
void conv_temp_phys(uint32_t raw);

/* DO physique : DO[umol/L] = DDDD/100 (affichage via printk) */
void conv_do_phys(uint32_t raw);

/* Temps cumulé LED : t[s] = valeur/100 (unité 10 ms) (affichage via printk) */
void conv_led_time(uint32_t raw);

/*
 * Analyse d'une réponse complète du capteur (sans CR/LF), ex. "tdo,1A2B,0FA0,5C,"
 * Vérifie le checksum, découpe les champs et affiche les valeurs converties.
 * Gère : do, sdo, tdo, stdo, tdon, stdon, tdona, stdona.
 */
void conversion_parse_response(const char *line);

#endif /* CONVERSION_H */