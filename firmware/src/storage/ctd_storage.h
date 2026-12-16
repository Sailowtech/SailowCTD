/*
 * ctd_storage.h - Minimal append-only storage on a microSD card (no thread)
 * Binary file CTD_STORAGE_FILE: a sequence of struct ctd_rec (16 bytes).
 * Test: ctd_storage_write() from main, ctd_storage_dump() to read it back on the PC.
 */
#ifndef CTD_STORAGE_H_
#define CTD_STORAGE_H_

#include <stdbool.h>
#include <stdint.h>

#include "../protocols/report.h"

/* Mount point (devicetree disk-name "SD") and measurement file */
#define CTD_STORAGE_MOUNT    "/SD:"
#define CTD_STORAGE_FILE     CTD_STORAGE_MOUNT "/CTD.BIN"

#define CTD_MAGIC            0x4354u /* "CT" */

/* id = (field << 8) | sensor  (sensor = index in sensors[], field = value number) */
#define CTD_ID(sensor, field)  ((uint16_t)(((field) << 8) | (sensor)))
#define CTD_ID_SENSOR(id)      ((id) & 0xFF)
#define CTD_ID_FIELD(id)       ((id) >> 8)

/* Time record (start and end of every acquisition, if the DS3231 clock is
 * set): links the boot-relative t_ms of the measurements to the real time.
 * t_ms = uptime at the start of a second, value = that second in Unix time
 * (UTC, read as uint32). Measurement at t: unix = value + (t - t_ms) / 1000,
 * using the last time record before it in the file (same power-up). */
#define CTD_ID_TIME            0xFFFFu

/* Metadata of an acquisition (protocols/metadata.c), written at its start,
 * right after its time record, all with the same t_ms:
 *   CTD_ID_START  every acquisition: value = its duration in seconds. Marks
 *                 the start: the records after it belong to this acquisition.
 *   CTD_ID_LAT    latitude,  in 1e-7 degree (46.5191 -> 465191000)
 *   CTD_ID_LON    longitude, in 1e-7 degree
 *   CTD_ID_NOTE   4 bytes of the note (UTF-8), in file order; the bytes are
 *                 in memory order in value, the last record padded with 0.
 * IDs 0xFF00 to 0xFFFF are reserved (sensor 255 is never used). */
#define CTD_ID_START           0xFFFBu
#define CTD_ID_NOTE            0xFFFCu
#define CTD_ID_LON             0xFFFDu
#define CTD_ID_LAT             0xFFFEu

/* One record: 16 bytes */
struct ctd_rec {
	uint16_t magic;   /* CTD_MAGIC */
	uint16_t id;      /* CTD_ID(sensor, field) */
	uint32_t t_ms;    /* timestamp */
	int32_t  value;   /* the value to store */
	uint32_t crc;     /* CRC32 of magic + id + t_ms + value */
};

/** Mounts the card and opens the file. erase_all = true: empties the file. */
int ctd_storage_init(bool erase_all);

/** Appends a value. 0 on success, -ENOSPC if the card is full, -ENODEV without a card. */
int ctd_storage_write(uint16_t id, uint32_t t_ms, int32_t value);

/** Reads record idx. 0 on success, -ENODATA past the end, -EBADMSG on a bad CRC. */
int ctd_storage_read(uint32_t idx, struct ctd_rec *out);

/** Appends a time record (CTD_ID_TIME). Same errors as ctd_storage_write(). */
int ctd_storage_write_time(uint32_t t_ms, int64_t unix_s);

/** Number of records written. */
uint32_t ctd_storage_count(void);

/** Prints every record through out (console or BLE). */
void ctd_storage_dump(report_out_t out);

/** Empties the measurement file. 0 on success. */
int ctd_storage_erase(void);

/** Prints the SD card state ("status" command). */
void ctd_storage_print_status(report_out_t out);

#endif /* CTD_STORAGE_H_ */
