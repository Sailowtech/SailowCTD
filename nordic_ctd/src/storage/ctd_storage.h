/*
 * ctd_storage.h - Stockage append-only minimal sur flash (sans thread)
 * Test : ctd_storage_write() depuis main, ctd_storage_dump() pour relire sur le PC (UART/VCOM).
 */
#ifndef CTD_STORAGE_H_
#define CTD_STORAGE_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/storage/flash_map.h>

/* Label devicetree de la partition (voir overlay) */
#define CTD_STORAGE_PART_ID  FIXED_PARTITION_ID(ctd_storage)

#define CTD_MAGIC            0x4354u /* "CT" */

/* Un enregistrement : 16 octets */
struct ctd_rec {
	uint16_t magic;   /* 0xFFFF + sensor 0xFFFF = emplacement vide */
	uint16_t sensor;  /* index du capteur (sensors[]) */
	uint32_t t_ms;    /* timestamp */
	int32_t  value;   /* la valeur a stocker */
	uint32_t crc;     /* CRC32 de magic + t_ms + value */
};

/** Ouvre la partition. erase_all = true : efface tout (long, une seule fois). */
int ctd_storage_init(bool erase_all);

/** Ajoute une valeur a la suite. 0 si OK, -ENOSPC si plein. */
int ctd_storage_write(uint16_t sensor, uint32_t t_ms, int32_t value);

/** Lit l'enregistrement idx. 0 OK, -ENODATA vide, -EBADMSG CRC invalide. */
int ctd_storage_read(uint32_t idx, struct ctd_rec *out);

/** Nombre d'enregistrements ecrits. */
uint32_t ctd_storage_count(void);

/** Affiche tous les enregistrements sur la console (printk). */
void ctd_storage_dump(void);

/** Efface toute la partition. 0 si OK. */
int ctd_storage_erase(void);

#endif /* CTD_STORAGE_H_ */
