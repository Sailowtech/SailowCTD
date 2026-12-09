#ifndef REPORT_H
#define REPORT_H

/*
 * Textes d'état partagés entre la console USB et le Bluetooth.
 * Chaque fonction écrit avec "out" : printk pour la console, ou la fonction
 * d'envoi BLE (ble.c) qui découpe le texte en notifications NUS.
 */

typedef void (*report_out_t)(const char *fmt, ...);

/* "status" : carte SD, bus, voies série et capteurs branchés.
 * Hors acquisition, interroge d'abord chaque capteur. */
void report_status(report_out_t out);

/* "sensors" : fiche de chaque capteur (format "clé: valeur", lu par
 * ctd_interface.html). Hors acquisition, teste aussi leur présence. */
void report_sensors(report_out_t out);

#endif /* REPORT_H */
