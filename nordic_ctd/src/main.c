#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>

#define MSG_SIZE 64

static const struct device *const uart = DEVICE_DT_GET(DT_ALIAS(sensor_uart));

K_MSGQ_DEFINE(rx_q, MSG_SIZE, 10, 4);

static char rx_buf[MSG_SIZE];
static int rx_pos;

/* ISR : assemble les octets reçus en lignes terminées par \r ou \n */
static void uart_cb(const struct device *dev, void *user_data)
{
    uint8_t c;

    if (!uart_irq_update(dev) || !uart_irq_rx_ready(dev)) {
        return;
    }

    while (uart_fifo_read(dev, &c, 1) == 1) {
        if ((c == '\n' || c == '\r') && rx_pos > 0) {
            rx_buf[rx_pos] = '\0';
            k_msgq_put(&rx_q, rx_buf, K_NO_WAIT);
            rx_pos = 0;
        } else if (rx_pos < MSG_SIZE - 1 && c != '\n' && c != '\r') {
            rx_buf[rx_pos++] = c;
        }
    }
}

/* Envoi d'une commande (si le capteur fonctionne en question/réponse) */
static void send_cmd(const char *cmd)
{
    for (; *cmd; cmd++) {
        uart_poll_out(uart, *cmd);
    }
    uart_poll_out(uart, '\r');
}

int main(void)
{
    char line[MSG_SIZE];

    if (!device_is_ready(uart)) {
        printk("UART non prêt\n");
        return 0;
    }

    uart_irq_callback_user_data_set(uart, uart_cb, NULL);
    uart_irq_rx_enable(uart);

    /* send_cmd("...");  // à décommenter si le capteur attend une requête */

    while (1) {
        if (k_msgq_get(&rx_q, line, K_SECONDS(5)) == 0) {
            printk("RX: %s\n", line);
            /* TODO : parser la trame (sscanf / strtof) selon le protocole */
        } else {
            printk("Timeout : aucune donnée reçue\n");
        }
    }
}