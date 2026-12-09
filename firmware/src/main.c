#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>

#include "sensors/sensor_profile.h"
#include "protocols/sensor_bus.h"

#include "storage/ctd_storage.h"
#include "acquisition.h"
#include "protocols/calibration.h"
#include "protocols/ble.h"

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
 * "sensors" : description de chaque capteur de sensors[].
 * Format "clé: valeur" (une info par ligne), lu aussi par ctd_interface.html.
 */
static void print_sensors(void)
{
    printk("--- capteurs: %d ---\n", N_SENSORS);
    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];
        int st = sensor_bus_check(i);   /* voie déjà prise par un autre capteur ? */

        if (st == 0) {
            st = sensor_bus_state(p->bus);
        }
        uint32_t mhz = p->acq_period_ms ? 1000000u / p->acq_period_ms : 0;   /* milli-Hz */

        printk("capteur %d: %s\n", i, p->name);
        if (p->description) {
            printk("  description: %s\n", p->description);
        }
        printk("  voie: %s\n", sensor_bus_name(p->bus));
        if (p->bus == SENSOR_BUS_I2C) {
            printk("  adresse: 0x%02x\n", p->i2c_addr);
            printk("  delai_lecture_ms: %u\n", p->i2c_wait_ms);
        } else {
            printk("  vitesse: %u bauds\n", p->baud);
        }
        if (st == 0) {
            printk("  etat: OK\n");
        } else {
            printk("  etat: ERREUR %d\n", st);
        }
        printk("  periode_ms: %u\n", p->acq_period_ms);
        printk("  frequence: %u.%03u Hz\n", mhz / 1000, mhz % 1000);
        printk("  timeout_ms: %u\n", p->acq_timeout_ms);
        printk("  requete: %s\n", (p->acq_cmd && p->acq_cmd[0]) ? p->acq_cmd : "(ecoute seule)");
        for (int f = 0; f < p->n_fields; f++) {
            printk("  grandeur %d: %s|%s\n", f, p->fields[f].name, p->fields[f].unit);
        }
        printk("  calibration: %u etape(s)\n", p->cal_steps ? p->n_cal_steps : 0);
    }
    printk("--- fin capteurs ---\n");
}

static void print_status(void)
{
    ctd_storage_print_status();
    sensor_bus_print_status();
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
            print_status();
            print_help();
            printk("> ");
        }
        prev = dtr;
        k_msleep(DTR_POLL_MS);
    }
#endif
}

K_THREAD_DEFINE(dtr_tid, 1024, dtr_thread, NULL, NULL, NULL, 7, 0, SYS_FOREVER_MS);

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
            ctd_storage_dump();
        } else if (strcmp(cmd, "status") == 0) {
            print_status();
        } else if (strcmp(cmd, "sensors") == 0) {
            print_sensors();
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
            calibration_run();
        } else if (strcmp(cmd, "reset") == 0) {
            printk("Effacement...\n");
            int rc = ctd_storage_erase();

            printk(rc ? "Erreur %d\n" : "Memoire videe\n", rc);
        } else if (strncmp(cmd, "tx ", 3) == 0) {
            char *e;
            long i = strtol(cmd + 3, &e, 10);

            if (e == cmd + 3 || *e != ' ' || i < 0 || i >= N_SENSORS) {
                printk("usage: tx <0|1> <texte>\n");
            } else {
                send_raw(sensors[i], e + 1);
            }
        } else {
            printk("Commande inconnue (help = liste des commandes)\n");
        }
    }
}
