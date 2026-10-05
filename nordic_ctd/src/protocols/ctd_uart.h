#ifndef CTD_UART_H
#define CTD_UART_H

/*
 * Couche UART brute, indépendante du capteur :
 * envoie et reçoit des octets, sans checksum, sans terminateur, sans affichage.
 * Baudrate, parité, etc. : définis dans le devicetree (alias sensor-uart1).
 */

#include <zephyr/kernel.h>
#include <stdint.h>
#include <stddef.h>

/* Initialise l'UART et active la réception. 0 si OK, -ENODEV si UART non prête. */
int ctd_uart_init(void);

/* Envoie 'len' octets tels quels (bloquant jusqu'à la fin de l'envoi). */
void ctd_uart_write(const uint8_t *data, size_t len);

/*
 * Lit les octets reçus (au plus 'size'). Attend jusqu'à 'timeout' s'il n'y en a aucun.
 * Retourne le nombre d'octets copiés dans buf, 0 si timeout.
 */
size_t ctd_uart_read(uint8_t *buf, size_t size, k_timeout_t timeout);

/* Jette tous les octets reçus non lus. */
void ctd_uart_flush_rx(void);

#endif /* CTD_UART_H */
