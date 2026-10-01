#include "ctd_uart.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/printk.h>
#include <stdio.h>
#include <string.h>

#define STACK_SZ  2048
#define SEND_MAX  80

RING_BUF_DECLARE(rx_ring, 1024);
static const struct device *ctd_uart = DEVICE_DT_GET(DT_ALIAS(sensor_uart1));

/* File des lignes complètes reçues (4 lignes max), lue par main */
K_MSGQ_DEFINE(line_q, CTD_LINE_MAX, 4, 1);

/* Prototypes */
static void rx_task(void *a, void *b, void *c);


/* Thread RX créé suspendu, démarré dans ctd_uart_init() */
K_THREAD_DEFINE(rx_thr, STACK_SZ, rx_task, NULL, NULL, NULL, 5, 0, -1);

/* ISR : transfert des données reçues vers le ring buffer */
static void uart_cb(const struct device *dev, void *user_data)
{
    uint8_t buf[32];

    if (!uart_irq_update(dev)) {
        return;
    }
    while (uart_irq_rx_ready(dev)) {
        int n = uart_fifo_read(dev, buf, sizeof(buf));
        if (n <= 0) {
            break;
        }
        ring_buf_put(&rx_ring, buf, n);
    }
}

/* Thread RX : dépile le ring buffer, affiche le RX brut, envoie chaque ligne à main */
static void rx_task(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    uint8_t buf[16];
    char line[CTD_LINE_MAX];
    size_t lpos = 0;
    bool in_rx = false;

    while (1) {
        uint32_t n = ring_buf_get(&rx_ring, buf, sizeof(buf));
        if (n == 0) {
            k_msleep(10);
            continue;
        }
        if (!in_rx) {
            printk("\nRX: ");
            in_rx = true;
        }
        for (uint32_t i = 0; i < n; i++) {
            uint8_t ch = buf[i];
            if (ch == '\r') {
                printk("<CR>");
            } else if (ch == '\n') {
                printk("<LF>\n");
                in_rx = false;
                line[lpos] = '\0';
                k_msgq_put(&line_q, line, K_NO_WAIT);   /* ligne perdue si file pleine */
                lpos = 0;
            } else if (ch >= 32 && ch < 127) {
                printk("%c", ch);
                if (lpos < CTD_LINE_MAX - 1) {
                    line[lpos++] = (char)ch;
                }
            } else {
                printk("<%02X>", ch);
            }
        }
    }
}

/* Checksum : somme des octets, complément à 1, octet de poids faible */
static uint8_t checksum(const char *s, size_t len)
{
    uint32_t sum = 0;

    for (size_t i = 0; i < len; i++) {
        sum += (uint8_t)s[i];
    }
    return (uint8_t)(~sum & 0xFF);
}

static void send_bytes(const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uart_poll_out(ctd_uart, s[i]);
    }
}

void ctd_uart_send(const char *cmd)
{
    char out[SEND_MAX + 16];
    int n;

    k_msgq_purge(&line_q);   /* oublie les anciennes réponses non lues */

    if (cmd[0] == '!') {
        /* Ex: "!tdo" -> "tdo,8C,\r\n" */
        n = snprintf(out, sizeof(out), "%s,", cmd + 1);
        n += snprintf(out + n, sizeof(out) - n, "%02X,", checksum(out, n));
    } else {
        n = snprintf(out, sizeof(out), "%s", cmd);
    }
    printk("TX: %s<CR><LF>\n", out);
    n += snprintf(out + n, sizeof(out) - n, "\r\n");
    send_bytes(out, n);
}

int ctd_uart_read_line(char *buf, size_t size, k_timeout_t timeout)
{
    char tmp[CTD_LINE_MAX];
    int ret = k_msgq_get(&line_q, tmp, timeout);

    if (ret != 0) {
        return ret;
    }
    strncpy(buf, tmp, size - 1);
    buf[size - 1] = '\0';
    return 0;
}

int ctd_uart_init(void)
{
    if (!device_is_ready(ctd_uart)) {
        printk("UART capteur non pret\n");
        return -ENODEV;
    }

    uart_irq_callback_user_data_set(ctd_uart, uart_cb, NULL);
    uart_irq_rx_enable(ctd_uart);
    k_thread_start(rx_thr);

    return 0;
}

void ctd_uart_stop(void)
{
    uart_irq_rx_disable(ctd_uart);
    k_thread_abort(rx_thr);
}