#ifndef SENSOR_BUS_H
#define SENSOR_BUS_H

/*
 * Accès bus (UART + I2C) aux capteurs, indépendant de leur contenu.
 * Remplace protocol.c/h, ctd_uart.c/h et i2c.c/h.
 * Bus, vitesse, broches : devicetree (alias sensor-uart1 et sensor-i2c).
 */

#include <zephyr/kernel.h>
#include <stddef.h>
#include "../sensors/sensor_profile.h"

/* Initialise l'UART (réception par IRQ) et vérifie l'I2C. 0 si OK, -ENODEV sinon. */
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

/* UART : vide la réception puis envoie txt + eol tels quels. */
void sensor_bus_uart_send_raw(const char *txt, const char *eol);

/* UART : un octet reçu. 0 si OK, -ETIMEDOUT sinon. */
int sensor_bus_uart_get_byte(uint8_t *b, k_timeout_t timeout);

#endif /* SENSOR_BUS_H */
