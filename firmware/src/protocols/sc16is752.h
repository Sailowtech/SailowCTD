#ifndef SC16IS752_H
#define SC16IS752_H

/*
 * Pilote minimal du SC16IS752 (pont I2C -> 2 UART), sans interruption :
 * la broche IRQ n'est pas reliée au nRF sur le PCB, la réception se lit
 * par scrutation (sc16is752_read()).
 * Adresse, quartz et broche de reset : devicetree (alias sensor-uart-bridge).
 */

#include <stddef.h>
#include <stdint.h>
#include <zephyr/kernel.h>

#define SC16IS752_CH_A 0
#define SC16IS752_CH_B 1

/* Reset matériel puis test de présence. 0 si OK, -ENODEV sinon. */
int sc16is752_init(void);

/* Configure le canal en <baud> 8N1, FIFO activées et vidées. */
int sc16is752_configure(uint8_t ch, uint32_t baud);

/* Envoie len octets (attend la place dans la FIFO d'émission). */
int sc16is752_write(uint8_t ch, const uint8_t *buf, size_t len, k_timeout_t timeout);

/* Lit les octets disponibles (max octets). Retourne leur nombre ou une erreur < 0. */
int sc16is752_read(uint8_t ch, uint8_t *buf, size_t max);

#endif /* SC16IS752_H */
