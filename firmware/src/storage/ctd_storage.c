/*
 * ctd_storage.c - Minimal append-only storage on a microSD card (no thread)
 *
 * Records (struct ctd_rec, 16 bytes) are written one after another
 * to CTD_STORAGE_FILE (FAT). Record i is at offset i * 16.
 * The file can also be read on a PC by removing the card.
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
static uint32_t next_rec;   /* number of records = next free slot */

static K_MUTEX_DEFINE(st_lock);

static uint32_t rec_crc(const struct ctd_rec *r)
{
	return crc32_ieee((const uint8_t *)r, offsetof(struct ctd_rec, crc));
}

static int init_err = -EAGAIN;   /* result of ctd_storage_init() (status command) */

static int storage_open(bool erase_all)
{
	struct fs_dirent st;
	int rc;

	fs_file_t_init(&file);

	rc = fs_mount(&mnt);
	if (rc) {
		printk("! SD card: mount failed (%d), card missing or not FAT?\n", rc);
		return rc;
	}

	rc = fs_open(&file, CTD_STORAGE_FILE, FS_O_CREATE | FS_O_RDWR);
	if (rc) {
		printk("! SD card: opening %s: %d\n", CTD_STORAGE_FILE, rc);
		return rc;
	}

	if (erase_all) {
		rc = fs_truncate(&file, 0);
		if (rc) {
			printk("! SD card: erasing: %d\n", rc);
			return rc;
		}
	}

	rc = fs_stat(CTD_STORAGE_FILE, &st);
	if (rc) {
		return rc;
	}
	/* An incomplete record at the end of the file (power loss) is ignored and overwritten */
	next_rec = st.size / REC_SIZE;
	ready = true;
	printk("Storage: %u records in %s\n", next_rec, CTD_STORAGE_FILE);
	return 0;
}

int ctd_storage_write(uint16_t id, uint32_t t_ms, int32_t value)
{
	struct ctd_rec r = {
		.magic = CTD_MAGIC,
		.id = id,
		.t_ms = t_ms,          /* time of the acquisition, not of the write */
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
		rc = fs_sync(&file);    /* data is on the card, even if power is lost right after */
	}
	if (rc == 0) {
		next_rec++;
	}
	k_mutex_unlock(&st_lock);
	return rc;
}

int ctd_storage_write_time(uint32_t t_ms, int64_t unix_s)
{
	return ctd_storage_write(CTD_ID_TIME, t_ms, (int32_t)(uint32_t)unix_s);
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

void ctd_storage_dump(report_out_t out)
{
	struct ctd_rec r;
	uint32_t count = next_rec;

	out("--- dump: %u record(s) ---\n", count);
	for (uint32_t i = 0; i < count; i++) {
		int rc = ctd_storage_read(i, &r);

		if (rc == 0 && r.id == CTD_ID_TIME) {
			out("%u: time t=%u ms unix=%u\n", i, r.t_ms, (uint32_t)r.value);
		} else if (rc == 0 && r.id == CTD_ID_START) {
			out("%u: start t=%u ms duration=%u\n", i, r.t_ms, (uint32_t)r.value);
		} else if (rc == 0 && (r.id == CTD_ID_LAT || r.id == CTD_ID_LON)) {
			out("%u: %s t=%u ms value=%d\n", i,
			    r.id == CTD_ID_LAT ? "lat" : "lon", r.t_ms, r.value);
		} else if (rc == 0 && r.id == CTD_ID_NOTE) {
			const uint8_t *b = (const uint8_t *)&r.value;

			out("%u: note t=%u ms hex=%02x%02x%02x%02x\n", i, r.t_ms,
			    b[0], b[1], b[2], b[3]);
		} else if (rc == 0) {
			out("%u: s=%u f=%u t=%u ms value=%d\n", i, CTD_ID_SENSOR(r.id),
			    CTD_ID_FIELD(r.id), r.t_ms, r.value);
		} else {
			out("%u: error %d\n", i, rc);
		}
	}
	out("--- end ---\n");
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

void ctd_storage_print_status(report_out_t out)
{
	out("SD card        : ");
	if (ready) {
		out("OK, %u record(s) in %s\n", next_rec, CTD_STORAGE_FILE);
	} else if (init_err == -EAGAIN) {
		out("not initialised yet\n");
	} else {
		out("ERROR %d (card missing, not FAT, or SPI problem)\n", init_err);
	}
}
