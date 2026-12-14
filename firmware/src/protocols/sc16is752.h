#ifndef SC16IS752_H
#define SC16IS752_H

/*
 * Minimal driver for the SC16IS752 (I2C -> 2 UART bridge), without
 * interrupts: the IRQ pin is not wired to the nRF on the PCB, so received
 * data is read by polling (sc16is752_read()).
 * Address, crystal and reset pin: devicetree (alias sensor-uart-bridge).
 */

#include <stddef.h>
#include <stdint.h>
#include <zephyr/kernel.h>

#define SC16IS752_CH_A 0
#define SC16IS752_CH_B 1

/* Hardware reset, then presence check. 0 on success, -ENODEV otherwise. */
int sc16is752_init(void);

/* Configures the channel as <baud> 8N1, FIFOs enabled and cleared. */
int sc16is752_configure(uint8_t ch, uint32_t baud);

/* Sends len bytes (waits for room in the TX FIFO). */
int sc16is752_write(uint8_t ch, const uint8_t *buf, size_t len, k_timeout_t timeout);

/* Reads the available bytes (at most max). Returns their count or an error < 0. */
int sc16is752_read(uint8_t ch, uint8_t *buf, size_t max);

#endif /* SC16IS752_H */
