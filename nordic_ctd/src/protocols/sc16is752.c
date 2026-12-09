#include "sc16is752.h"

#include <errno.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#define BRIDGE_NODE DT_ALIAS(sensor_uart_bridge)

static const struct i2c_dt_spec bridge = I2C_DT_SPEC_GET(BRIDGE_NODE);
static const struct gpio_dt_spec reset_pin = GPIO_DT_SPEC_GET_OR(BRIDGE_NODE, reset_gpios, {0});
#define XTAL_HZ DT_PROP(BRIDGE_NODE, clock_frequency)

/* Registres (datasheet SC16IS752, tableau 10) */
#define REG_RHR    0x00   /* lecture  : FIFO de réception      */
#define REG_THR    0x00   /* écriture : FIFO d'émission        */
#define REG_IER    0x01
#define REG_FCR    0x02
#define REG_LCR    0x03
#define REG_MCR    0x04
#define REG_LSR    0x05
#define REG_SPR    0x07   /* registre libre : test de présence */
#define REG_TXLVL  0x08   /* place libre dans la FIFO TX       */
#define REG_RXLVL  0x09   /* octets dans la FIFO RX            */
#define REG_DLL    0x00   /* si LCR[7] = 1 */
#define REG_DLH    0x01   /* si LCR[7] = 1 */

#define LCR_DIVISOR_LATCH  0x80
#define LCR_8N1            0x03
#define FCR_FIFO_ENABLE    0x01
#define FCR_RX_RESET       0x02
#define FCR_TX_RESET       0x04

#define FIFO_SIZE          64

/* Octet de sous-adresse : registre en bits 6..3, canal en bits 2..1 */
static inline uint8_t subaddr(uint8_t reg, uint8_t ch)
{
	return (uint8_t)((reg << 3) | (ch << 1));
}

static int reg_write(uint8_t ch, uint8_t reg, uint8_t val)
{
	uint8_t buf[2] = { subaddr(reg, ch), val };

	return i2c_write_dt(&bridge, buf, sizeof(buf));
}

static int reg_read(uint8_t ch, uint8_t reg, uint8_t *val)
{
	uint8_t a = subaddr(reg, ch);

	return i2c_write_read_dt(&bridge, &a, 1, val, 1);
}

int sc16is752_init(void)
{
	uint8_t v;

	if (!device_is_ready(bridge.bus)) {
		return -ENODEV;
	}

	/* ~RESET (P0.17) : impulsion, puis relâché. Sans ça le pont reste en reset. */
	if (reset_pin.port) {
		if (!gpio_is_ready_dt(&reset_pin) ||
		    gpio_pin_configure_dt(&reset_pin, GPIO_OUTPUT_ACTIVE) != 0) {
			return -ENODEV;
		}
		k_msleep(1);
		gpio_pin_set_dt(&reset_pin, 0);
		k_msleep(5);
	}

	/* Test de présence : écrire puis relire le registre SPR */
	if (reg_write(SC16IS752_CH_A, REG_SPR, 0x5A) != 0 ||
	    reg_read(SC16IS752_CH_A, REG_SPR, &v) != 0 || v != 0x5A) {
		printk("! SC16IS752 absent (0x%02x)\n", bridge.addr);
		return -ENODEV;
	}
	return 0;
}

int sc16is752_configure(uint8_t ch, uint32_t baud)
{
	if (ch > SC16IS752_CH_B || baud == 0) {
		return -EINVAL;
	}

	/* diviseur = quartz / (16 x baud), arrondi ; erreur > 2 % refusée */
	uint32_t div = (XTAL_HZ / 16 + baud / 2) / baud;

	if (div == 0 || div > 0xFFFF) {
		return -EINVAL;
	}
	uint32_t real = XTAL_HZ / 16 / div;
	uint32_t err = (real > baud ? real - baud : baud - real) * 100 / baud;

	if (err > 2) {
		printk("! SC16IS752: %u bauds impossible avec ce quartz (%u)\n", baud, real);
		return -EINVAL;
	}

	int rc = reg_write(ch, REG_LCR, LCR_DIVISOR_LATCH);

	rc = rc ?: reg_write(ch, REG_DLL, div & 0xFF);
	rc = rc ?: reg_write(ch, REG_DLH, div >> 8);
	rc = rc ?: reg_write(ch, REG_LCR, LCR_8N1);
	rc = rc ?: reg_write(ch, REG_MCR, 0x00);      /* prescaler /1 */
	rc = rc ?: reg_write(ch, REG_FCR, FCR_FIFO_ENABLE | FCR_RX_RESET | FCR_TX_RESET);
	rc = rc ?: reg_write(ch, REG_IER, 0x00);      /* pas d'IRQ : scrutation */
	return rc;
}

int sc16is752_write(uint8_t ch, const uint8_t *buf, size_t len, k_timeout_t timeout)
{
	k_timepoint_t end = sys_timepoint_calc(timeout);
	uint8_t frame[1 + FIFO_SIZE];

	while (len > 0) {
		uint8_t room;
		int rc = reg_read(ch, REG_TXLVL, &room);

		if (rc) {
			return rc;
		}
		if (room == 0) {
			if (sys_timepoint_expired(end)) {
				return -ETIMEDOUT;
			}
			k_msleep(1);
			continue;
		}

		/* Plusieurs octets vers THR en une transaction : ils vont dans la FIFO */
		size_t n = MIN(len, MIN(room, FIFO_SIZE));

		frame[0] = subaddr(REG_THR, ch);
		memcpy(&frame[1], buf, n);
		rc = i2c_write_dt(&bridge, frame, n + 1);
		if (rc) {
			return rc;
		}
		buf += n;
		len -= n;
	}
	return 0;
}

int sc16is752_read(uint8_t ch, uint8_t *buf, size_t max)
{
	uint8_t level;
	int rc = reg_read(ch, REG_RXLVL, &level);

	if (rc) {
		return rc;
	}
	size_t n = MIN((size_t)level, max);

	if (n == 0) {
		return 0;
	}
	uint8_t a = subaddr(REG_RHR, ch);

	rc = i2c_write_read_dt(&bridge, &a, 1, buf, n);
	return rc ? rc : (int)n;
}
