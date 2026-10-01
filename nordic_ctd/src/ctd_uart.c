#include "ctd_uart.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/printk.h>
#include <stdio.h>
#include <string.h>

#define STACK_SZ  2048
#define INPUT_MAX 64


RING_BUF_DECLARE(rx_ring, 1024);
static const struct device *ctd_uart = DEVICE_DT_GET(DT_ALIAS(sensor_uart1));




/* Prototype of function */
static void rx_task(void *a, void *b, void *c);
static void uart_cb(const struct device *dev, void *user_data);
static uint8_t checksum(const char *s, size_t len);
static void send_bytes(const char *s, size_t len);



/* 
 * Macro Zephyr qui :
 * 1. Alloue la stack de 2048 octets
 * 2. Crée la structure du thread (nommé 'rx_thr')
 * 3. Le thread est créé dans un état suspendu.
 * 4.k_thread_start(&rx_thr) plus tard pour le démarrer.
 */
K_THREAD_DEFINE(rx_thr, STACK_SZ, rx_task, NULL, NULL, NULL, 5, 0,-1);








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

/* Thread d'affichage : dépile le ring buffer et affiche tout le contenu RX */
static void rx_task(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    uint8_t buf[16];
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
            } else if (ch >= 32 && ch < 127) {
                printk("%c", ch);
            } else {
                printk("<%02X>", ch);
            }
        }
    }
}

/* Calcul du checksum : somme des octets, complément à 1, octet de poids faible */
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

static void send_line(const char *line)
{
    char out[INPUT_MAX + 16];
    int n;

    if (line[0] == '!') {
        /* Ex: "!spts" -> "spts,09,\r\n" */
        n = snprintf(out, sizeof(out), "%s,", line + 1);
        n += snprintf(out + n, sizeof(out) - n, "%02X,",
                      checksum(out, n));
    } else {
        n = snprintf(out, sizeof(out), "%s", line);
    }
    printk("TX: %s<CR><LF>\n", out);
    n += snprintf(out + n, sizeof(out) - n, "\r\n");
    send_bytes(out, n);
}

int ctd_uart_terminal_start(void)
{
    char line[INPUT_MAX];
    size_t pos = 0;

    if (!device_is_ready(ctd_uart)) {
        printk("UART capteur non pret\n");
        return -ENODEV;
    }

    console_init();

    /* 1. On configure l'interruption UART */
    uart_irq_callback_user_data_set(ctd_uart, uart_cb, NULL);
    uart_irq_rx_enable(ctd_uart);

    /* 2. On démarre explicitement le thread ici */
    k_thread_start(rx_thr);

    

    

    printk("Terminal ACTD-OEMR. Tape un message + Entree.\n");
    printk("  texte normal : envoye tel quel + CR LF\n");
    printk("  !spts        : ajoute le checksum automatiquement\n> ");

    while (1) {
        int c = console_getchar();

        if (c < 0) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            printk("\n");
            if (pos > 0) {
                line[pos] = '\0';
                send_line(line);
                pos = 0;
            }
            printk("> ");
        } else if ((c == 0x08 || c == 0x7F) && pos > 0) {
            pos--;
            printk("\b \b");
        } else if (c >= 32 && c < 127 && pos < INPUT_MAX - 1) {
            line[pos++] = (char)c;
            printk("%c", c);
        }
    }

    return 0;
}