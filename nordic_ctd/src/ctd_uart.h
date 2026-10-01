#ifndef CTD_UART_H_
#define CTD_UART_H_

/**
 * @brief Initialise le périphérique UART, lance le thread de réception
 *        et exécute la boucle interactive du terminal.
 * 
 * @return int 0 en cas de succès, valeur négative en cas d'erreur.
 */
int ctd_uart_terminal_start(void);

#endif /* CTD_UART_H_ */