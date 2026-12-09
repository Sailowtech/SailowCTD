/*
 * ctd_storage.c - Stockage append-only minimal sur carte microSD (sans thread)
 *
 * Les enregistrements (struct ctd_rec, 16 octets) sont ecrits a la suite
 * dans CTD_STORAGE_FILE (FAT). L'enregistrement i est a l'offset i * 16.
 * Le fichier peut aussi etre relu sur PC en retirant la carte.
 */
#include "ctd_storage.h"

#include <errno.h>
#include <stddef.h>
#include <zephyr/kernel.h>
#include <zephyr/fs/fs.h>
#include <ff.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/printk.h>

#define REC_SIZE  sizeof(struct ctd_rec)

static FATFS fat_fs;
static struct fs_mount_t mnt = {
	.type = FS_FATFS,
	.fs_data = &fat_fs,
	.mnt_point = CTD_STORAGE_MOUNT,
};

static struct fs_file_t file;
static bool ready;
static uint32_t next_rec;   /* nombre d'enregistrements = prochain emplacement libre */

static K_MUTEX_DEFINE(st_lock);

static uint32_t rec_crc(const struct ctd_rec *r)
{
	return crc32_ieee((const uint8_t *)r, offsetof(struct ctd_rec, crc));
}

static int init_err = -EAGAIN;   /* resultat de ctd_storage_init() (commande status) */

static int storage_open(bool erase_all)
{
	struct fs_dirent st;
	int rc;

	fs_file_t_init(&file);

	rc = fs_mount(&mnt);
	if (rc) {
		printk("! carte SD: montage impossible (%d), carte absente ou non FAT ?\n", rc);
		return rc;
	}

	rc = fs_open(&file, CTD_STORAGE_FILE, FS_O_CREATE | FS_O_RDWR);
	if (rc) {
		printk("! carte SD: ouverture %s: %d\n", CTD_STORAGE_FILE, rc);
		return rc;
	}

	if (erase_all) {
		rc = fs_truncate(&file, 0);
		if (rc) {
			printk("! carte SD: effacement: %d\n", rc);
			return rc;
		}
	}

	rc = fs_stat(CTD_STORAGE_FILE, &st);
	if (rc) {
		return rc;
	}
	/* Un enregistrement incomplet en fin de fichier (coupure) est ignore et ecrase */
	next_rec = st.size / REC_SIZE;
	ready = true;
	printk("Stockage: %u enregistrements dans %s\n", next_rec, CTD_STORAGE_FILE);
	return 0;
}

int ctd_storage_write(uint16_t id, uint32_t t_ms, int32_t value)
{
	struct ctd_rec r = {
		.magic = CTD_MAGIC,
		.id = id,
		.t_ms = t_ms,          /* heure de l'acquisition, pas de l'ecriture */
		.value = value,
	};
	int rc;

	r.crc = rec_crc(&r);

	k_mutex_lock(&st_lock, K_FOREVER);
	if (!ready) {
		k_mutex_unlock(&st_lock);
		return -ENODEV;
	}

	rc = fs_seek(&file, (off_t)next_rec * REC_SIZE, FS_SEEK_SET);
	if (rc == 0) {
		ssize_t n = fs_write(&file, &r, REC_SIZE);

		rc = (n == REC_SIZE) ? 0 : (n < 0 ? (int)n : -ENOSPC);
	}
	if (rc == 0) {
		rc = fs_sync(&file);    /* donnee sur la carte, meme si coupure ensuite */
	}
	if (rc == 0) {
		next_rec++;
	}
	k_mutex_unlock(&st_lock);
	return rc;
}

int ctd_storage_read(uint32_t idx, struct ctd_rec *out)
{
	int rc;

	k_mutex_lock(&st_lock, K_FOREVER);
	if (!ready) {
		k_mutex_unlock(&st_lock);
		return -ENODEV;
	}
	if (idx >= next_rec) {
		k_mutex_unlock(&st_lock);
		return -ENODATA;
	}

	rc = fs_seek(&file, (off_t)idx * REC_SIZE, FS_SEEK_SET);
	if (rc == 0) {
		ssize_t n = fs_read(&file, out, REC_SIZE);

		rc = (n == REC_SIZE) ? 0 : (n < 0 ? (int)n : -ENODATA);
	}
	k_mutex_unlock(&st_lock);

	if (rc) {
		return rc;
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
	uint32_t count = next_rec;

	printk("--- dump: %u enregistrement(s) ---\n", count);
	for (uint32_t i = 0; i < count; i++) {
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
	int rc;

	k_mutex_lock(&st_lock, K_FOREVER);
	if (!ready) {
		k_mutex_unlock(&st_lock);
		return -ENODEV;
	}
	rc = fs_truncate(&file, 0);
	if (rc == 0) {
		rc = fs_sync(&file);
	}
	if (rc == 0) {
		next_rec = 0;
	}
	k_mutex_unlock(&st_lock);
	return rc;
}

int ctd_storage_init(bool erase_all)
{
	init_err = storage_open(erase_all);
	return init_err;
}

void ctd_storage_print_status(void)
{
	printk("Carte SD       : ");
	if (ready) {
		printk("OK, %u enregistrement(s) dans %s\n", next_rec, CTD_STORAGE_FILE);
	} else if (init_err == -EAGAIN) {
		printk("pas encore initialisee\n");
	} else {
		printk("ERREUR %d (carte absente, non FAT, ou probleme SPI)\n", init_err);
	}
}
