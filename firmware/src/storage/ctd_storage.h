/*
 * ctd_storage.h - Stockage append-only minimal sur carte microSD (sans thread)
 * Fichier binaire CTD_STORAGE_FILE : une suite de struct ctd_rec (16 octets).
 * Test : ctd_storage_write() depuis main, ctd_storage_dump() pour relire sur le PC.
 */
#ifndef CTD_STORAGE_H_
#define CTD_STORAGE_H_

#include <stdbool.h>
#include <stdint.h>

#include "../protocols/report.h"

/* Point de montage (disk-name "SD" du devicetree) et fichier de mesures */
#define CTD_STORAGE_MOUNT    "/SD:"
#define CTD_STORAGE_FILE     CTD_STORAGE_MOUNT "/CTD.BIN"

#define CTD_MAGIC            0x4354u /* "CT" */

/* id = (champ << 8) | capteur  (capteur = index dans sensors[], champ = n° de la valeur) */
#define CTD_ID(sensor, field)  ((uint16_t)(((field) << 8) | (sensor)))
#define CTD_ID_SENSOR(id)      ((id) & 0xFF)
#define CTD_ID_FIELD(id)       ((id) >> 8)

/* Un enregistrement : 16 octets */
struct ctd_rec {
	uint16_t magic;   /* CTD_MAGIC */
	uint16_t id;      /* CTD_ID(capteur, champ) */
	uint32_t t_ms;    /* timestamp */
	int32_t  value;   /* la valeur a stocker */
	uint32_t crc;     /* CRC32 de magic + id + t_ms + value */
};

/** Monte la carte et ouvre le fichier. erase_all = true : vide le fichier. */
int ctd_storage_init(bool erase_all);

/** Ajoute une valeur a la suite. 0 si OK, -ENOSPC si carte pleine, -ENODEV sans carte. */
int ctd_storage_write(uint16_t id, uint32_t t_ms, int32_t value);

/** Lit l'enregistrement idx. 0 OK, -ENODATA au-dela de la fin, -EBADMSG CRC invalide. */
int ctd_storage_read(uint32_t idx, struct ctd_rec *out);

/** Nombre d'enregistrements ecrits. */
uint32_t ctd_storage_count(void);

/** Affiche tous les enregistrements sur la console (printk). */
void ctd_storage_dump(report_out_t out);

/** Vide le fichier de mesures. 0 si OK. */
int ctd_storage_erase(void);

/** Affiche l'etat de la carte SD (commande "status"). */
void ctd_storage_print_status(report_out_t out);

#endif /* CTD_STORAGE_H_ */
