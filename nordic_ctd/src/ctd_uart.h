#ifndef CTD_UART_H
#define CTD_UART_H

#include <zephyr/kernel.h>
#include <stddef.h>

#define CTD_LINE_MAX 96

/* Initialise l'UART capteur et démarre la réception. 0 si OK, code d'erreur sinon. */
int ctd_uart_init(void);

/*
 * Envoie une commande au capteur (+ CR LF).
 * Si la commande commence par '!', le checksum est ajouté automatiquement :
 * "!tdo" -> "tdo,8C,\r\n". Vide aussi les anciennes lignes reçues non lues.
 */
void ctd_uart_send(const char *cmd);

/*
 * Attend une ligne complète reçue du capteur (sans CR/LF).
 * Retourne 0 si une ligne a été copiée dans buf, un code négatif si timeout.
 */
int ctd_uart_read_line(char *buf, size_t size, k_timeout_t timeout);

void ctd_uart_stop(void);

#endif /* CTD_UART_H */