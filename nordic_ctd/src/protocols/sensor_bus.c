#include "sensor_bus.h"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/ring_buffer.h>
#include <string.h>
#include <errno.h>

static const struct device *uart_dev = DEVICE_DT_GET(DT_ALIAS(sensor_uart1));
static const struct device *i2c_dev  = DEVICE_DT_GET(DT_ALIAS(sensor_i2c));

/* ------------------------------------------------------------------ */
/* UART : réception par IRQ -> ring buffer                             */
/* ------------------------------------------------------------------ */

RING_BUF_DECLARE(rx_ring, 1024);
K_SEM_DEFINE(rx_sem, 0, 1);   /* signale l'arrivée d'octets */

static void uart_cb(const struct device *dev, void *user_data)
{
    uint8_t buf[32];
    bool got = false;

    ARG_UNUSED(user_data);

    if (!uart_irq_update(dev)) {
        return;
    }
    while (uart_irq_rx_ready(dev)) {
        int n = uart_fifo_read(dev, buf, sizeof(buf));

        if (n <= 0) {
            break;
        }
        ring_buf_put(&rx_ring, buf, n);   /* octets perdus si le buffer est plein */
        got = true;
    }
    if (got) {
        k_sem_give(&rx_sem);
    }
}

int sensor_bus_init(void)
{
    if (!device_is_ready(uart_dev) || !device_is_ready(i2c_dev)) {
        return -ENODEV;
    }
    uart_irq_callback_user_data_set(uart_dev, uart_cb, NULL);
    uart_irq_rx_enable(uart_dev);
    return 0;
}

/* Un octet reçu, -ETIMEDOUT si rien avant 'end' */
static int uart_get_byte(uint8_t *b, k_timepoint_t end)
{
    while (ring_buf_get(&rx_ring, b, 1) == 0) {
        if (k_sem_take(&rx_sem, sys_timepoint_timeout(end)) != 0) {
            return -ETIMEDOUT;
        }
    }
    return 0;
}

static int uart_query(const struct sensor_profile *p, char *resp, size_t size,
                      k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);
    char frame[SENSOR_LINE_MAX];
    size_t n;

    /* Requête : fournie par le capteur (checksum...) ou "cmd" + eol */
    bool listen_only = !p->build_request && p->acq_cmd[0] == '\0';

    n = 0;
    if (!listen_only) {
        if (p->build_request) {
            n = p->build_request(p->acq_cmd, frame, sizeof(frame));
        } else {
            size_t c = strlen(p->acq_cmd), e = strlen(p->eol);
            n = (c + e <= sizeof(frame)) ? c + e : 0;
            if (n) { memcpy(frame, p->acq_cmd, c); memcpy(frame + c, p->eol, e); }
        }
        if (n == 0) {
            return -EMSGSIZE;
        }
    }

    ring_buf_reset(&rx_ring);
    k_sem_reset(&rx_sem);
    for (size_t i = 0; i < n; i++) {
        uart_poll_out(uart_dev, frame[i]);
    }

    /* Réponse : jusqu'au dernier caractère de eol ; \r et \n ignorés */
    size_t eol_len = strlen(p->eol);
    char end_ch = eol_len ? p->eol[eol_len - 1] : '\n';
    size_t len = 0;

    if (listen_only) {
        /* jette la fin de la trame en cours (tronquée) */
        uint8_t skip;

        do {
            if (uart_get_byte(&skip, end) != 0) {
                return -ETIMEDOUT;
            }
        } while (skip != (uint8_t)end_ch);
    }

    while (1) {
        uint8_t b;

        if (uart_get_byte(&b, end) != 0) {
            return -ETIMEDOUT;
        }
        if (b == (uint8_t)end_ch) {
            if (len == 0) {
                continue;            /* ligne vide : on ignore */
            }
            break;
        }
        if (b == '\r' || b == '\n') {
            continue;
        }
        if (len < size - 1) {
            resp[len++] = (char)b;
        }
    }
    resp[len] = '\0';
    return 0;
}

/* ------------------------------------------------------------------ */
/* I2C (EZO) : commande ASCII, délai, puis lecture "code + texte + 0"  */
/* Code : 1 = OK, 2 = erreur de syntaxe, 254 = pas prêt, 255 = no data */
/* ------------------------------------------------------------------ */

#define I2C_REPLY_MAX 64
#define I2C_POLL_MS   50

int sensor_bus_i2c_query(const struct sensor_profile *p, const char *cmd,
                         char *resp, size_t size, k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);
    uint8_t buf[I2C_REPLY_MAX];
    int ret = i2c_write(i2c_dev, (const uint8_t *)cmd, strlen(cmd), p->i2c_addr);

    if (ret) {
        return ret;
    }
    k_msleep(p->i2c_wait_ms);

    while (1) {
        ret = i2c_read(i2c_dev, buf, sizeof(buf), p->i2c_addr);
        if (ret) {
            return ret;
        }
        switch (buf[0]) {
        case 1: {
            size_t n = 0;

            while (n + 1 < sizeof(buf) && n < size - 1 && buf[1 + n] != 0) {
                resp[n] = (char)buf[1 + n];
                n++;
            }
            resp[n] = '\0';
            return 0;
        }
        case 254:
            break;                    /* mesure pas encore prête */
        case 255:
            return -ENODATA;
        default:
            return -EIO;
        }
        if (sys_timepoint_expired(end)) {
            return -ETIMEDOUT;
        }
        k_msleep(I2C_POLL_MS);
    }
}

/* ------------------------------------------------------------------ */

int sensor_bus_query(const struct sensor_profile *p, char *resp, size_t size,
                     k_timeout_t timeout)
{
    return (p->bus == SENSOR_BUS_I2C)
               ? sensor_bus_i2c_query(p, p->acq_cmd, resp, size, timeout)
               : uart_query(p, resp, size, timeout);
}

/* ------------------------------------------------------------------ */
/* Accès brut UART (commande "tx" de main.c)                           */
/* ------------------------------------------------------------------ */

void sensor_bus_uart_send_raw(const char *txt, const char *eol)
{
    ring_buf_reset(&rx_ring);
    k_sem_reset(&rx_sem);
    for (const char *s = txt; *s; s++) {
        uart_poll_out(uart_dev, *s);
    }
    for (const char *s = eol; *s; s++) {
        uart_poll_out(uart_dev, *s);
    }
}

int sensor_bus_uart_get_byte(uint8_t *b, k_timeout_t timeout)
{
    return uart_get_byte(b, sys_timepoint_calc(timeout));
}
