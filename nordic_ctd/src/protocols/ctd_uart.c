#include "ctd_uart.h"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/ring_buffer.h>

RING_BUF_DECLARE(rx_ring, 1024);
K_SEM_DEFINE(rx_sem, 0, 1);   /* signale l'arrivée d'octets */

static const struct device *ctd_uart = DEVICE_DT_GET(DT_ALIAS(sensor_uart1));

/* ISR : transfert des octets reçus vers le ring buffer */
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

int ctd_uart_init(void)
{
    if (!device_is_ready(ctd_uart)) {
        return -ENODEV;
    }
    uart_irq_callback_user_data_set(ctd_uart, uart_cb, NULL);
    uart_irq_rx_enable(ctd_uart);
    return 0;
}

void ctd_uart_write(const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uart_poll_out(ctd_uart, data[i]);
    }
}

size_t ctd_uart_read(uint8_t *buf, size_t size, k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);

    while (1) {
        size_t n = ring_buf_get(&rx_ring, buf, size);

        if (n > 0) {
            return n;
        }
        if (k_sem_take(&rx_sem, sys_timepoint_timeout(end)) != 0) {
            return 0;   /* timeout */
        }
    }
}

void ctd_uart_flush_rx(void)
{
    ring_buf_reset(&rx_ring);
    k_sem_reset(&rx_sem);
}
