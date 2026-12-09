#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/sys/printk.h>
#include <bluetooth/services/nus.h>
#include <string.h>
#include <errno.h>

#include "ble.h"
#include "../acquisition.h"
#include "../storage/ctd_storage.h"

/* ------------------------------------------------------------------ */
/* Annonce et connexion                                               */
/* ------------------------------------------------------------------ */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
            sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static void adv_start(void)
{
    int rc = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), NULL, 0);

    if (rc == -EALREADY) {
        return;                       /* déjà en annonce */
    }
    if (rc) {
        printk("BLE adv erreur %d\n", rc);
    } else {
        printk("BLE: annonce en cours\n");
    }
}

static void on_connected(struct bt_conn *c, uint8_t err)
{
    printk("BLE: connecte (err %u)\n", err);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
    printk("BLE: deconnecte (raison %u)\n", reason);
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
/* Envoi NUS avec nouvel essai si les buffers d'émission sont pleins  */
/* ------------------------------------------------------------------ */

static int nus_send_retry(struct bt_conn *conn, const char *s, size_t n)
{
    for (int i = 0; i < 50; i++) {
        int err = bt_nus_send(conn, (const uint8_t *)s, n);

        if (err != -ENOMEM) {
            return err;
        }
        k_msleep(20);
    }
    return -ENOMEM;
}

/* ------------------------------------------------------------------ */
/* Commande "read" : exécutée dans un thread dédié, pas dans le       */
/* callback de réception (qui tourne dans le thread interne du BLE)   */
/* ------------------------------------------------------------------ */

static K_SEM_DEFINE(read_sem, 0, 1);
static struct bt_conn *read_conn;   /* NULL = aucune lecture en cours */

static void read_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    while (1) {
        k_sem_take(&read_sem, K_FOREVER);

        struct ctd_rec rec;
        char buf[48];
        uint32_t idx = 0;

        while (ctd_storage_read(idx, &rec) == 0) {
            int n = snprintk(buf, sizeof(buf), "%u,%u,%u,%u,%d\n",
                             idx, CTD_ID_SENSOR(rec.id),
                             CTD_ID_FIELD(rec.id), rec.t_ms, rec.value);

            if (nus_send_retry(read_conn, buf, n) != 0) {
                printk("Erreur envoi NUS idx %u\n", idx);
                break;
            }
            idx++;
            k_msleep(100);   /* laisse respirer la pile BLE */
        }
        nus_send_retry(read_conn, "EOF\n", 4);

        bt_conn_unref(read_conn);
        read_conn = NULL;
    }
}

K_THREAD_DEFINE(read_tid, 2048, read_thread, NULL, NULL, NULL, 7, 0, 0);

/* ------------------------------------------------------------------ */
/* Réception des commandes (Nordic UART Service)                      */
/* ------------------------------------------------------------------ */

static void nus_received(struct bt_conn *conn, const uint8_t *const data,
                         uint16_t len)
{
    char cmd[32];

    len = MIN(len, sizeof(cmd) - 1);
    memcpy(cmd, data, len);
    while (len > 0 && (cmd[len - 1] == '\r' || cmd[len - 1] == '\n')) {
        len--;
    }
    cmd[len] = '\0';

    printk("BLE RX: %s\n", cmd);

    if (strcmp(cmd, "start") == 0 || strncmp(cmd, "start ", 6) == 0) {
        int rc = acquisition_command(cmd + 5);   /* "start" ou "start <secondes>" */
        const char *r = (rc == 0)       ? "OK start\n"
                      : (rc == -EBUSY)  ? "ERR deja en cours\n"
                                        : "ERR duree invalide\n";

        bt_nus_send(conn, r, strlen(r));
    } else if (strcmp(cmd, "stop") == 0) {
        acquisition_stop();
        bt_nus_send(conn, "OK stop\n", 8);
    } else if (strcmp(cmd, "read") == 0) {
        if (read_conn == NULL) {             /* pas de lecture déjà en cours */
            read_conn = bt_conn_ref(conn);
            k_sem_give(&read_sem);
        }
    } else {
        bt_nus_send(conn, "commande inconnue\n", 18);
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