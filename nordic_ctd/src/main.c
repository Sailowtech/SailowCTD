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


#include <string.h>

#define RAW_EOL      "\r"   /* EZO : "\r" ; mets "\r\n" pour le RINKO */
#define RAW_WAIT_MS  1500   /* durée totale d'écoute après l'envoi */

/* Envoie un texte brut sur l'UART capteur et affiche la réponse */
static void send_raw(const char *txt)
{
    ctd_uart_flush_rx();
    ctd_uart_write((const uint8_t *)txt, strlen(txt));
    ctd_uart_write((const uint8_t *)RAW_EOL, strlen(RAW_EOL));

    k_timepoint_t end = sys_timepoint_calc(K_MSEC(RAW_WAIT_MS));
    uint8_t b;
    bool got = false;

    printk("<< ");
    while (ctd_uart_read(&b, 1, sys_timepoint_timeout(end)) > 0) {
        got = true;
        if (b == '\r') {
            printk("\n   ");
        } else if (b == '\n') {
            /* ignoré */
        } else if (b >= 32 && b < 127) {
            printk("%c", b);
        } else {
            printk("<%02X>", b);
        }
    }
    printk(got ? "\n" : "(rien recu)\n");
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
    printk("Commandes: start, reset, read, tx <texte>\n");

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
        else if (strncmp(cmd, "tx ", 3) == 0) {
            send_raw(cmd + 3);
        }
        else {
            printk("Commande inconnue\n");
        }
        
        
    }
}