/*
 * metadata.h - Position and note of the next acquisition ("pos" and "note")
 *
 * Set before "start", kept in RAM, written to the SD card at the start of
 * the next acquisition (records CTD_ID_START, _LAT, _LON, _NOTE: see
 * ctd_storage.h), then cleared so that they never end up on a later
 * acquisition by mistake.
 */
#ifndef METADATA_H_
#define METADATA_H_

#include <stdint.h>

#define METADATA_NOTE_MAX  64   /* bytes (UTF-8: an accented letter takes 2) */

/** "pos", "pos <lat> <lon>" (decimal degrees) or "pos clear". arg = the text
 * after "pos". Prints the result through out. 0 on success. */
int metadata_pos_command(const char *arg, void (*out)(const char *fmt, ...));

/** "note", "note <text>" or "note clear". Same as metadata_pos_command(). */
int metadata_note_command(const char *arg, void (*out)(const char *fmt, ...));

/** Writes the start record (planned duration), then the pending position and
 * note, all at t_ms, and clears them. Called by acquisition_trigger(). */
void metadata_write(uint32_t t_ms, uint32_t duration_s);

#endif /* METADATA_H_ */
