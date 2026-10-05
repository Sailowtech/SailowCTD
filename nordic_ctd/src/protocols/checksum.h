#ifndef CHECKSUM_H
#define CHECKSUM_H

#include <stdint.h>
#include <stddef.h>

/* Algorithmes de checksum disponibles. À déclarer dans le profil du capteur. */
enum checksum_type {
    CHECKSUM_NONE = 0,         /* pas de checksum (valeur par défaut) */
    CHECKSUM_SUM_COMPLEMENT,   /* ~(somme des octets) & 0xFF  (RINKO FT) */
    CHECKSUM_XOR,              /* XOR de tous les octets (style NMEA) */
};

/* Calcule le checksum de 'data' (len octets) selon l'algorithme choisi. */
uint8_t checksum_compute(enum checksum_type type, const char *data, size_t len);

#endif /* CHECKSUM_H */
