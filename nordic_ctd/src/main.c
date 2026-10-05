#include <zephyr/kernel.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>
#include "protocols/ctd_uart.h"
#include "conversion.h"
 
#define CMD_MAX 64

static size_t read_user_line(char *buf, size_t size);

int main(void)
{
    char cmd[CMD_MAX];
    char resp[CTD_LINE_MAX];
    int ret;

    console_init();

    ret = ctd_uart_init();
    if (ret < 0) {
        return ret;
    }

    printk("Terminal ACTD-OEMR.\n");
    printk("  texte normal : envoye tel quel + CR LF\n");
    printk("  !tdo         : ajoute le checksum automatiquement\n");

    while (1) {
        printk("> ");
        if (read_user_line(cmd, sizeof(cmd)) == 0) {
            continue;
        }

        ctd_uart_send(cmd);

        /* 10 s : le capteur met ~5 s à répondre s'il sort de veille */
        if (ctd_uart_read_line(resp, sizeof(resp), K_SECONDS(10)) == 0) {
            conversion_parse_response(resp);
        } else {
            printk("Pas de reponse (timeout)\n");
        }
    }
}


/* Lit une ligne au clavier (avec écho et backspace). Retourne la longueur. */
static size_t read_user_line(char *buf, size_t size)
{
    size_t pos = 0;

    while (1) {
        int c = console_getchar();

        if (c < 0) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            printk("\n");
            buf[pos] = '\0';
            return pos;
        } else if ((c == 0x08 || c == 0x7F) && pos > 0) {
            pos--;
            printk("\b \b");
        } else if (c >= 32 && c < 127 && pos < size - 1) {
            buf[pos++] = (char)c;
            printk("%c", c);
        }
    }
}