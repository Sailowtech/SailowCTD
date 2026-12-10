#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>

#include "sensors/sensor_profile.h"
#include "protocols/sensor_bus.h"

#include "storage/ctd_storage.h"
#include "protocols/acquisition.h"
#include "protocols/calibration.h"
#include "protocols/ble.h"
#include "protocols/report.h"

#include <string.h>
#include <stdlib.h>

#define RAW_WAIT_MS  1500   /* durée totale d'écoute après l'envoi */

/* Envoie un texte brut au capteur et affiche la réponse */
static void send_raw(const struct sensor_profile *sp, const char *txt)
{
    if (sp->bus == SENSOR_BUS_I2C) {
        char resp[SENSOR_LINE_MAX];
        int rc = sensor_bus_i2c_query(sp, txt, resp, sizeof(resp), K_MSEC(RAW_WAIT_MS));

        if (rc == 0) {
            printk("<< %s\n", resp);
        } else {
            printk("<< erreur %d\n", rc);   /* normal pour I2C,x / Baud,x / Sleep */
        }
        return;
    }

    if (sp->build_request) {
        /* checksum et fin de ligne ajoutés par le profil du capteur */
        char frame[SENSOR_LINE_MAX];
        size_t n = sp->build_request(txt, frame, sizeof(frame) - 1);

        if (n == 0) {
            printk("<< commande trop longue\n");
            return;
        }
        frame[n] = '\0';
        if (sensor_bus_uart_send_raw(sp, frame, "") != 0) {
            printk("<< port indisponible\n");
            return;
        }
    } else {
        if (sensor_bus_uart_send_raw(sp, txt, sp->eol) != 0) {
            printk("<< port indisponible\n");
            return;
        }
    }

    k_timepoint_t end = sys_timepoint_calc(K_MSEC(RAW_WAIT_MS));
    uint8_t b;
    bool got = false;

    printk("<< ");
    while (sensor_bus_uart_get_byte(sp, &b, sys_timepoint_timeout(end)) == 0) {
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

static void print_help(void)
{
    printk("Commandes:\n"
           "  start [s]         lance une acquisition de s secondes (defaut %u, max %u)\n"
           "  stop              arrete l'acquisition en cours\n"
           "  read              affiche les mesures enregistrees\n"
           "  reset             efface les mesures\n"
           "  cal               calibration guidee\n"
           "  status            etat de la carte SD et des bus capteurs\n"
           "  sensors           capteurs branches : grandeurs, unites, frequence, voie\n"
           "  help              cette aide\n"
           "  tx <n> <texte>    envoie un texte brut au capteur n :", ACQ_DEFAULT_S, ACQ_MAX_S);
    for (int i = 0; i < N_SENSORS; i++) {
        printk(" %d=%s", i, sensors[i]->name);
    }
    printk("\n");
}

/*
 * Console USB (CDC ACM) : les messages du démarrage partent avant que le
 * terminal soit ouvert et sont perdus. On surveille DTR (activé par le
 * terminal à l'ouverture du port) pour réafficher l'accueil à chaque
 * connexion. Ne bloque jamais : la carte démarre aussi sans USB.
 */
#define DTR_POLL_MS  200

static void dtr_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

#if DT_HAS_CHOSEN(zephyr_console) && defined(CONFIG_UART_LINE_CTRL)
    const struct device *con = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
    uint32_t prev = 0;

    while (1) {
        uint32_t dtr = 0;

        if (uart_line_ctrl_get(con, UART_LINE_CTRL_DTR, &dtr) != 0) {
            return;                     /* console sans DTR : rien à faire */
        }
        if (dtr && !prev) {
            k_msleep(300);              /* laisse le terminal finir d'ouvrir le port */
            printk("\n=== Sonde CTD ===\n");
            report_status(printk);
            print_help();
            printk("> ");
        }
        prev = dtr;
        k_msleep(DTR_POLL_MS);
    }
#endif
}

/* 2048 : report_status() interroge les capteurs (tampons de trame sur la pile) */
K_THREAD_DEFINE(dtr_tid, 2048, dtr_thread, NULL, NULL, NULL, 7, 0, SYS_FOREVER_MS);

int main(void)
{
    char cmd[64];

    console_init();
    ctd_storage_init(false);

    acquisition_start();   /* initialise aussi le bus capteurs (UART + I2C) */
    ble_start();
    print_help();
    k_thread_start(dtr_tid);   /* réaffiche l'accueil à l'ouverture du terminal */

    while (1) {
        printk("> ");
        if (console_read_line(cmd, sizeof(cmd)) == 0) {
            continue;
        }
        if (strcmp(cmd, "read") == 0) {
            ctd_storage_dump(printk);
        } else if (strcmp(cmd, "status") == 0) {
            report_status(printk);
        } else if (strcmp(cmd, "sensors") == 0) {
            report_sensors(printk);
        } else if (strcmp(cmd, "help") == 0) {
            print_help();
        } else if (strcmp(cmd, "start") == 0 || strncmp(cmd, "start ", 6) == 0) {
            acquisition_command(cmd + 5);
        } else if (strcmp(cmd, "stop") == 0) {
            if (acquisition_running()) {
                acquisition_stop();
                printk("Arret demande\n");
            } else {
                printk("Aucune acquisition en cours\n");
            }
        } else if (strcmp(cmd, "cal") == 0) {
            if (!acquisition_reserve()) {
                printk("! acquisition en cours : arrete-la d'abord (stop)\n");
            } else {
                calibration_run();
                acquisition_release();
            }
        } else if (strcmp(cmd, "reset") == 0) {
            printk("Effacement...\n");
            int rc = ctd_storage_erase();

            printk(rc ? "Erreur %d\n" : "Memoire videe\n", rc);
        } else if (strncmp(cmd, "tx ", 3) == 0) {
            char *e;
            long i = strtol(cmd + 3, &e, 10);

            if (e == cmd + 3 || *e != ' ' || i < 0 || i >= N_SENSORS) {
                printk("usage: tx <0|1> <texte>\n");
            } else if (!acquisition_reserve()) {
                printk("! acquisition en cours : arrete-la d'abord (stop)\n");
            } else {
                send_raw(sensors[i], e + 1);
                acquisition_release();
            }
        } else {
            printk("Commande inconnue (help = liste des commandes)\n");
        }
    }
}
