#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <stdlib.h>

#define LINE_MAX_LEN 64
#define STACK_SZ     2048

static const struct device *ctd_uart = DEVICE_DT_GET(DT_ALIAS(sensor_uart));

K_MSGQ_DEFINE(line_q, LINE_MAX_LEN, 8, 4);

static char   rx_buf[LINE_MAX_LEN];
static size_t rx_pos;

/* ISR : assemble les octets en lignes */
static void uart_cb(const struct device *dev, void *user_data)
{
    uint8_t c;

    if (!uart_irq_update(dev)) {
        return;
    }
    while (uart_irq_rx_ready(dev)) {
        if (uart_fifo_read(dev, &c, 1) != 1) {
            break;
        }
        if (c == '\n' || c == '\r') {
            if (rx_pos > 0) {
                rx_buf[rx_pos] = '\0';
                k_msgq_put(&line_q, rx_buf, K_NO_WAIT);
                rx_pos = 0;
            }
        } else if (rx_pos < LINE_MAX_LEN - 1) {
            rx_buf[rx_pos++] = c;
        } else {
            rx_pos = 0;   /* ligne trop longue : on jette */
        }
    }
}

/* "spts,1A2B,3C4D,5E6F" -> p=..., t=..., s=... */
static void parse_line(char *line)
{
    char *save;
    char *hdr = strtok_r(line, ",", &save);

    if (hdr == NULL || hdr[0] != 's') {
        return;   /* pas une trame valide */
    }

    printk("[CTD] %s:", hdr);
    for (size_t i = 1; hdr[i] != '\0'; i++) {
        char *tok = strtok_r(NULL, ",", &save);
        if (tok == NULL) {
            printk(" (trame incomplète)\n");
            return;
        }
        uint32_t v = strtoul(tok, NULL, 16);
        printk(" %c=%u (0x%X)", hdr[i], v, v);
    }
    printk("\n");
}

K_THREAD_STACK_DEFINE(acquire_stack, STACK_SZ);
static struct k_thread acquire_thr;

static void acquire_task(void *a, void *b, void *c)
{
    char line[LINE_MAX_LEN];

    while (1) {
        k_msgq_get(&line_q, line, K_FOREVER);
        parse_line(line);
    }
}

int main(void)
{
    if (!device_is_ready(ctd_uart)) {
        printk("UART non prêt\n");
        return -1;
    }

    uart_irq_callback_user_data_set(ctd_uart, uart_cb, NULL);
    uart_irq_rx_enable(ctd_uart);

    k_thread_create(&acquire_thr, acquire_stack, STACK_SZ,
                    acquire_task, NULL, NULL, NULL, 5, 0, K_NO_WAIT);
    k_thread_name_set(&acquire_thr, "acquire");

    printk("ACTD-OEMR: réception démarrée\n");
    return 0;
}