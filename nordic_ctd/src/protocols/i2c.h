#ifndef CTD_I2C_H
#define CTD_I2C_H

/*
 * Couche I2C brute, indépendante du capteur :
 * écrit et lit des octets à une adresse 7 bits, sans interprétation.
 * Bus, vitesse, broches : définis dans le devicetree (alias sensor-i2c).
 */

#include <zephyr/kernel.h>
#include <stdint.h>
#include <stddef.h>

/* Vérifie que le bus est prêt. 0 si OK, -ENODEV sinon. */
int ctd_i2c_init(void);

/* Écrit 'len' octets à l'adresse 'addr'. 0 si OK, code négatif sinon (ex. -EIO si NACK). */
int ctd_i2c_write(uint16_t addr, const uint8_t *data, size_t len);

/* Lit 'len' octets depuis l'adresse 'addr'. 0 si OK, code négatif sinon. */
int ctd_i2c_read(uint16_t addr, uint8_t *buf, size_t len);

#endif /* CTD_I2C_H */
