#include <zephyr/kernel.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>
#include "protocols/ctd_uart.h"
#include "sensors/sensor_profile.h"
#include "protocols/protocol.h"
#include "sensors/conversion.h"
#include "storage/ctd_storage.h"
#include "acquisition.h"
#include "ble.h"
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
    char cmd[64];

    console_init();

    int ret = ctd_uart_init();
    if (ret < 0) {
        printk("UART capteur non pret\n");
        return ret;
    }
    ctd_storage_init(false);

    acquisition_start();
    ble_start();
    printk("Commandes: start, reset, read\n");

    while (1) {
        printk("> ");
        if (read_user_line(cmd, sizeof(cmd)) == 0) {
            continue;
        }
        if (strcmp(cmd, "read") == 0) {
            ctd_storage_dump();
        }
        else if (strcmp(cmd, "start") == 0) {
            acquisition_trigger();
        
        }
        else if (strcmp(cmd, "reset") == 0) {
            printk("Effacement...\n");
            int rc = ctd_storage_erase();
            printk(rc ? "Erreur %d\n" : "Memoire videe\n", rc);
        }
        else {
            printk("Commande inconnue\n");
        }
        
        
    }
}