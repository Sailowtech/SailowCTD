#ifndef SENSOR_BUS_H
#define SENSOR_BUS_H

/*
 * Accès bus (UART + I2C) aux capteurs, indépendant de leur contenu.
 * Remplace protocol.c/h, ctd_uart.c/h et i2c.c/h.
 * Port et vitesse : profil du capteur (.bus, .baud).
 * Broches : devicetree de la carte (alias sensor-rs232, sensor-i2c,
 * sensor-uart-bridge = SC16IS752 pour UART_A / UART_B).
 */

#include <zephyr/kernel.h>
#include <stddef.h>
#include "../sensors/sensor_profile.h"
#include "report.h"

/* Initialise les ports utilisés par sensors[] (RS232 par IRQ, UART_A/B par
 * scrutation du SC16IS752) et vérifie l'I2C. 0 si OK, erreur < 0 sinon
 * (les ports qui marchent restent utilisables). */
int sensor_bus_init(void);

/*
 * Interroge le capteur p avec p->acq_cmd, sur le bus de son profil.
 * resp reçoit la réponse brute (UART : sans eol ; I2C : sans octet de statut).
 * 0 si OK, -ETIMEDOUT, -EMSGSIZE, -EIO, -ENODATA ou l'erreur du bus.
 */
int sensor_bus_query(const struct sensor_profile *p, char *resp, size_t size,
                     k_timeout_t timeout);

/* Comme sensor_bus_query(), mais avec une commande au choix (calibration...).
 * UART : le checksum est ajouté par le profil (build_request) s'il y en a un. */
int sensor_bus_command(const struct sensor_profile *p, const char *cmd, char *resp,
                       size_t size, k_timeout_t timeout);

/* --- Accès brut (commande "tx" de main.c), sans checksum ni conversion --- */

/* I2C : écrit cmd, attend p->i2c_wait_ms, lit la réponse ASCII (même codes d'erreur). */
int sensor_bus_i2c_query(const struct sensor_profile *p, const char *cmd,
                         char *resp, size_t size, k_timeout_t timeout);

/* UART (port de p) : vide la réception puis envoie txt + eol tels quels. */
int sensor_bus_uart_send_raw(const struct sensor_profile *p, const char *txt,
                             const char *eol);

/* UART (port de p) : un octet reçu. 0 si OK, -ETIMEDOUT sinon. */
int sensor_bus_uart_get_byte(const struct sensor_profile *p, uint8_t *b,
                             k_timeout_t timeout);

/* Affiche l'état du bus I2C, du SC16IS752, de chaque voie série et des
 * capteurs branchés dessus (commande "status"). probe = true : interroge
 * d'abord chaque capteur (à éviter pendant une acquisition). */
void sensor_bus_print_status(report_out_t out, bool probe);

/* Présence de sensors[idx] en un mot : "OK", "absent", "inconnue" ou
 * "ERREUR n" (écrit dans buf). D'après sa dernière requête. */
const char *sensor_bus_presence_str(int idx, char *buf, size_t size);

/* 0 si le capteur sensors[idx] peut être utilisé, -EADDRINUSE si sa voie
 * (port série ou adresse I2C) est déjà prise par un capteur placé avant lui
 * dans sensors[]. Valable après sensor_bus_init(). */
int sensor_bus_check(int idx);

/* Résultat de la dernière requête du capteur sensors[idx] (acquisition,
 * calibration ou sensor_bus_probe) : 0 = il a répondu, 1 = jamais interrogé,
 * < 0 = erreur (-ETIMEDOUT : pas de réponse sur un port série ; -EIO : pas
 * d'acquittement sur l'I2C, en général capteur absent). */
int sensor_bus_presence(int idx);

/* Envoie une requête de mesure à sensors[idx] pour voir s'il est branché.
 * Met à jour sensor_bus_presence(). Bloque jusqu'à acq_timeout_ms. */
int sensor_bus_probe(int idx);

/* Nom de la voie ("RS232", "UART_A", "I2C"...). */
const char *sensor_bus_name(enum sensor_bus bus);

/* 0 si la voie est prête, sinon son erreur d'initialisation. */
int sensor_bus_state(enum sensor_bus bus);

#endif /* SENSOR_BUS_H */
