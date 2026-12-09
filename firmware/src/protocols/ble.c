#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/sys/printk.h>
#include <bluetooth/services/nus.h>
#include <zephyr/sys/atomic.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>

#include "ble.h"
#include "acquisition.h"
#include "report.h"
#include "../storage/ctd_storage.h"

/*
 * Bluetooth LE : Nordic UART Service (NUS), même texte que la console USB.
 * Le téléphone ou la page web (Web Bluetooth) envoie une commande par
 * écriture ; les réponses et les messages de l'acquisition (mesures en
 * direct, début, fin) arrivent en notifications, ligne par ligne.
 */

/* ------------------------------------------------------------------ */
/* Annonce et connexion                                               */
/* ------------------------------------------------------------------ */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
            sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

/* Réponse au scan : l'UUID du NUS, pour que la page web filtre la sonde */
static const struct bt_data sd[] = {
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_VAL),
};

static void adv_start(void)
{
    int rc = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

    if (rc == -EALREADY) {
        return;                       /* déjà en annonce */
    }
    if (rc) {
        printk("BLE adv erreur %d\n", rc);
    } else {
        printk("BLE: annonce en cours\n");
    }
}

/* Connexion en cours (une seule). conn_lock : tenu très peu de temps, juste
 * pour prendre une référence ; on_disconnected() tourne dans le thread BLE. */
static struct bt_conn *cur_conn;
static K_MUTEX_DEFINE(conn_lock);

static void on_connected(struct bt_conn *c, uint8_t err)
{
    printk("BLE: connecte (err %u)\n", err);
    if (err) {
        return;
    }
    k_mutex_lock(&conn_lock, K_FOREVER);
    if (cur_conn == NULL) {
        cur_conn = bt_conn_ref(c);
    }
    k_mutex_unlock(&conn_lock);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
    printk("BLE: deconnecte (raison %u)\n", reason);
    k_mutex_lock(&conn_lock, K_FOREVER);
    if (cur_conn == c) {
        bt_conn_unref(cur_conn);
        cur_conn = NULL;
    }
    k_mutex_unlock(&conn_lock);
    /* Pas d'annonce ici : la connexion n'est pas encore libérée
     * (bt_le_adv_start renverrait -ENOMEM). Voir on_recycled(). */
}

/* Appelé quand l'objet connexion est libéré (après une déconnexion ou une
 * connexion ratée) : on peut redevenir visible. */
static void on_recycled(void)
{
    adv_start();
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
    .recycled     = on_recycled,
};

/* ------------------------------------------------------------------ */
/* Envoi                                                               */
/* ------------------------------------------------------------------ */

/* Une ligne entière à la fois : les mesures en direct (threads
 * d'acquisition) et les réponses aux commandes ne se mélangent pas. */
static K_MUTEX_DEFINE(line_lock);

/* Envoie n octets en morceaux de la taille max d'une notification (MTU
 * négocié, 20 octets au minimum). tries : essais de 20 ms si les buffers
 * d'émission sont pleins. */
static int nus_send_all(struct bt_conn *conn, const char *s, size_t n, int tries)
{
    uint32_t chunk = bt_nus_get_mtu(conn);

    if (chunk == 0) {
        chunk = 20;
    }
    while (n > 0) {
        size_t k = MIN(n, chunk);
        int err;

        for (int i = 0; ; i++) {
            err = bt_nus_send(conn, (const uint8_t *)s, k);
            if (err != -ENOMEM || i + 1 >= tries) {
                break;
            }
            k_msleep(20);
        }
        if (err) {
            return err;
        }
        s += k;
        n -= k;
    }
    return 0;
}

static int send_text(const char *s, size_t n, int tries)
{
    struct bt_conn *c;

    k_mutex_lock(&conn_lock, K_FOREVER);
    c = cur_conn ? bt_conn_ref(cur_conn) : NULL;
    k_mutex_unlock(&conn_lock);
    if (c == NULL) {
        return -ENOTCONN;
    }
    k_mutex_lock(&line_lock, K_FOREVER);
    int err = nus_send_all(c, s, n, tries);
    k_mutex_unlock(&line_lock);
    bt_conn_unref(c);
    return err;
}

/* Messages "spontanés" (mesures en direct, début et fin d'acquisition) :
 * ble_print() les dépose dans live_q sans jamais attendre, live_thread les
 * envoie. Une liaison lente ou un long "read" ne retarde donc pas les threads
 * d'acquisition : au pire des lignes sont perdues (comptées dans live_lost). */
#define LIVE_LINE_MAX 128
K_MSGQ_DEFINE(live_q, LIVE_LINE_MAX, 16, 1);
static atomic_t live_lost;

void ble_print(const char *s)
{
    char msg[LIVE_LINE_MAX];
    size_t n;

    if (s == NULL || s[0] == '\0' || cur_conn == NULL) {
        return;                            /* personne n'écoute */
    }
    n = strlen(s);
    if (n >= sizeof(msg)) {                /* tronqué, mais toujours une ligne */
        n = sizeof(msg) - 1;
        memcpy(msg, s, n - 1);
        msg[n - 1] = '\n';
    } else {
        memcpy(msg, s, n);
    }
    msg[n] = '\0';
    if (k_msgq_put(&live_q, msg, K_NO_WAIT) != 0) {
        atomic_inc(&live_lost);
    }
}

static void live_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    char msg[LIVE_LINE_MAX];

    while (1) {
        k_msgq_get(&live_q, msg, K_FOREVER);
        (void)send_text(msg, strlen(msg), 10);

        atomic_val_t lost = atomic_set(&live_lost, 0);

        if (lost) {
            char note[48];
            int n = snprintk(note, sizeof(note), "! BLE: %ld ligne(s) perdue(s)\n", (long)lost);

            (void)send_text(note, n, 10);
        }
    }
}

K_THREAD_DEFINE(live_tid, 1536, live_thread, NULL, NULL, NULL, 7, 0, 0);

/* Sortie des réponses aux commandes, même signature que printk : le texte
 * est accumulé et envoyé ligne par ligne (report.c écrit des morceaux de
 * ligne). Utilisée seulement par cmd_thread. */
static char line[128];
static size_t line_len;
static int line_err;

static void ble_flush(void)
{
    if (line_len && !line_err) {
        line_err = send_text(line, line_len, 50);
        k_msleep(20);            /* laisse respirer la pile BLE (gros "read") */
    }
    line_len = 0;
}

static void ble_out(const char *fmt, ...)
{
    char tmp[128];
    va_list ap;

    va_start(ap, fmt);
    int n = vsnprintk(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);

    n = MIN(n, (int)sizeof(tmp) - 1);
    for (int i = 0; i < n; i++) {
        line[line_len++] = tmp[i];
        if (tmp[i] == '\n' || line_len == sizeof(line)) {
            ble_flush();
        }
    }
}

/* ------------------------------------------------------------------ */
/* Commandes : exécutées dans l'ordre par un thread dédié, pas dans le */
/* callback de réception (thread interne du BLE, qui ne doit jamais    */
/* attendre : il traite aussi la libération des buffers d'émission).   */
/* ------------------------------------------------------------------ */

#define CMD_MAX 32
K_MSGQ_DEFINE(cmd_q, CMD_MAX, 4, 1);

static void ble_help(void)
{
    ble_out("Commandes BLE:\n");
    ble_out("  start [s]  lance une acquisition (defaut %u s, max %u s)\n",
            ACQ_DEFAULT_S, ACQ_MAX_S);
    ble_out("  stop       arrete l'acquisition\n");
    ble_out("  read       mesures enregistrees sur la carte SD\n");
    ble_out("  reset      efface les mesures\n");
    ble_out("  status     etat de la carte SD, des bus et des capteurs\n");
    ble_out("  sensors    fiche de chaque capteur\n");
    ble_out("  help       cette aide\n");
    ble_out("(calibration et tx : par la console USB)\n");
}

static void run_command(const char *cmd)
{
    if (strcmp(cmd, "start") == 0 || strncmp(cmd, "start ", 6) == 0) {
        /* réponse ("Acquisition lancee pour N s"...) envoyée par acquisition.c */
        acquisition_command(cmd + 5);
    } else if (strcmp(cmd, "stop") == 0) {
        acquisition_stop();
        ble_out("OK stop\n");
    } else if (strcmp(cmd, "read") == 0) {
        ctd_storage_dump(ble_out);           /* même format que la console USB */
    } else if (strcmp(cmd, "reset") == 0) {
        ble_out("Effacement...\n");
        ble_flush();
        int rc = ctd_storage_erase();

        if (rc) {
            ble_out("Erreur %d\n", rc);
        } else {
            ble_out("Memoire videe\n");
        }
    } else if (strcmp(cmd, "status") == 0) {
        report_status(ble_out);
    } else if (strcmp(cmd, "sensors") == 0) {
        report_sensors(ble_out);
    } else if (strcmp(cmd, "help") == 0) {
        ble_help();
    } else {
        ble_out("Commande inconnue (help = liste des commandes)\n");
    }
}

static void cmd_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    char cmd[CMD_MAX];

    while (1) {
        k_msgq_get(&cmd_q, cmd, K_FOREVER);
        line_len = 0;
        line_err = 0;
        run_command(cmd);
        ble_flush();
        if (line_err) {
            printk("BLE: envoi interrompu (%d)\n", line_err);
        }
    }
}

/* report_status() interroge les capteurs : tampons de trame sur la pile */
K_THREAD_DEFINE(cmd_tid, 3072, cmd_thread, NULL, NULL, NULL, 7, 0, 0);

/* ------------------------------------------------------------------ */
/* Réception des commandes (Nordic UART Service)                      */
/* ------------------------------------------------------------------ */

static void nus_received(struct bt_conn *conn, const uint8_t *const data,
                         uint16_t len)
{
    char cmd[CMD_MAX];

    len = MIN(len, sizeof(cmd) - 1);
    memcpy(cmd, data, len);
    while (len > 0 && (cmd[len - 1] == '\r' || cmd[len - 1] == '\n')) {
        len--;
    }
    cmd[len] = '\0';
    if (len == 0) {
        return;
    }

    printk("BLE RX: %s\n", cmd);

    /* "stop" agit tout de suite, même pendant un long "read" */
    if (strcmp(cmd, "stop") == 0) {
        acquisition_stop();
    }
    if (k_msgq_put(&cmd_q, cmd, K_NO_WAIT) != 0) {
        bt_nus_send(conn, "! occupe, reessayer\n", 20);
    }
}

static struct bt_nus_cb nus_cb = {
    .received = nus_received,
};

/* ------------------------------------------------------------------ */
/* Démarrage                                                          */
/* ------------------------------------------------------------------ */

int ble_start(void)
{
    int rc = bt_enable(NULL);

    if (rc) {
        return rc;
    }

    rc = bt_nus_init(&nus_cb);
    if (rc) {
        return rc;
    }

    adv_start();
    return 0;
}
