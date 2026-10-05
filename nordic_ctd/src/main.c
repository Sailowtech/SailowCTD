#include <zephyr/kernel.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>
#include "protocols/ctd_uart.h"
#include "sensors/sensor_profile.h"
#include "protocols/protocol.h"
#include "conversion.h"
#include "storage/ctd_storage.h"

#define CMD_MAX 64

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

int main(void)
{
    const struct sensor_profile *p = active_sensor;
    char cmd[CMD_MAX];
    char resp[PROTO_LINE_MAX];
    int ret;

    console_init();

    ret = ctd_uart_init();
    if (ret < 0) {
        printk("UART capteur non pret\n");
        return ret;
    }
    ctd_storage_init(false);   /* true la 1re fois : efface la partition */

	

    
    printk("Capteur : %s\n", p->name);
    printk("Tape une commande (ex: tdo). Checksum et fin de ligne ajoutes automatiquement.\n");

    while (1) {
        printk("> ");
        if (read_user_line(cmd, sizeof(cmd)) == 0) {
            continue;
        }

        ret = protocol_send(p, cmd);
        if (ret < 0) {
            printk("Commande trop longue\n");
            continue;
        }

        /* 10 s : le capteur met ~5 s a repondre s'il sort de veille */
        ret = protocol_read_line(p, resp, sizeof(resp), K_SECONDS(10));
        if (ret == -ETIMEDOUT) {
            printk("Pas de reponse (timeout)\n");
        } else if (ret == -EBADMSG) {
            printk("RX: %s\n  ! checksum invalide\n", resp);
        } else if (ret == 0) {
            printk("RX: %s\n", resp);
            conversion_parse_response(resp);
            ctd_storage_write();   /* stocke une valeur */
	        ctd_storage_dump();        /* affiche tout ce qui est en flash */
        }
    }
    
}
