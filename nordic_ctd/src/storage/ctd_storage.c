/*
 * ctd_storage.c - Stockage append-only minimal sur flash (sans thread)
 */
#include "ctd_storage.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/printk.h>

#define REC_SIZE  sizeof(struct ctd_rec)

static const struct flash_area *fa;
static uint32_t n_recs;     /* capacite */
static uint32_t next_rec;   /* prochain emplacement libre */

static K_MUTEX_DEFINE(st_lock);

static uint32_t rec_crc(const struct ctd_rec *r)
{
	return crc32_ieee((const uint8_t *)r, offsetof(struct ctd_rec, crc));
}

static bool rec_is_empty(uint32_t idx)
{
	uint32_t magic;

	if (flash_area_read(fa, idx * REC_SIZE, &magic, sizeof(magic)) != 0) {
		return false; /* doute : ne pas ecraser */
	}
	return magic == 0xFFFFFFFFu;
}

/* Premier emplacement vide, par dichotomie (on n'ecrit qu'a la suite) */
static uint32_t find_end(void)
{
	uint32_t lo = 0, hi = n_recs;

	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;

		if (rec_is_empty(mid)) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	return lo;
}

int ctd_storage_init(bool erase_all)
{
	int rc = flash_area_open(CTD_STORAGE_PART_ID, &fa);

	if (rc) {
		printk("flash_area_open: %d\n", rc);
		return rc;
	}

	n_recs = fa->fa_size / REC_SIZE;

	if (erase_all) {
		printk("Effacement de la partition (peut prendre plusieurs secondes)...\n");
		rc = flash_area_erase(fa, 0, fa->fa_size);
		if (rc) {
			printk("flash_area_erase: %d\n", rc);
			return rc;
		}
	}

	next_rec = find_end();
	printk("Stockage: %u/%u enregistrements\n", next_rec, n_recs);
	return 0;
}



int ctd_storage_write(uint16_t id, uint32_t t_ms, int32_t value)
{
    k_mutex_lock(&st_lock, K_FOREVER);

    if (next_rec >= n_recs) {
        k_mutex_unlock(&st_lock);
        return -ENOSPC;
    }

    struct ctd_rec r = {
        .magic = CTD_MAGIC,
        .id = id,
        .t_ms  = t_ms,          /* heure de l'acquisition, pas de l'écriture */
        .value = value,
    };
    r.crc = rec_crc(&r);

    int rc = flash_area_write(fa, next_rec * REC_SIZE, &r, REC_SIZE);

    if (rc == 0) {
        next_rec++;
    }
    k_mutex_unlock(&st_lock);
    return rc;
}

int ctd_storage_read(uint32_t idx, struct ctd_rec *out)
{
    if (idx >= n_recs) {
        return -EINVAL;
    }

    k_mutex_lock(&st_lock, K_FOREVER);
    int rc = flash_area_read(fa, idx * REC_SIZE, out, REC_SIZE);
    k_mutex_unlock(&st_lock);

    if (rc) {
        return rc;
    }
    if (out->magic == 0xFFFF && out->id == 0xFFFF) {
        return -ENODATA;
    }
    if (out->magic != CTD_MAGIC || out->crc != rec_crc(out)) {
        return -EBADMSG;
    }
    return 0;
}

uint32_t ctd_storage_count(void)
{
	return next_rec;
}

void ctd_storage_dump(void)
{
	struct ctd_rec r;

	printk("--- dump: %u enregistrement(s) ---\n", next_rec);
	for (uint32_t i = 0; i < next_rec; i++) {
		int rc = ctd_storage_read(i, &r);

		if (rc == 0) {
			printk("%u: s=%u f=%u t=%u ms value=%d\n", i, CTD_ID_SENSOR(r.id),
			       CTD_ID_FIELD(r.id), r.t_ms, r.value);
		} else {
			printk("%u: erreur %d\n", i, rc);
		}
	}
	printk("--- fin ---\n");
}


int ctd_storage_erase(void)
{
    k_mutex_lock(&st_lock, K_FOREVER);

    int rc = flash_area_erase(fa, 0, fa->fa_size);

    if (rc == 0) {
        next_rec = 0;
    }
    k_mutex_unlock(&st_lock);
    return rc;
}