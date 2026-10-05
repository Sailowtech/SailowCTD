#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/sys/printk.h>

#include "ble.h"

#include <bluetooth/services/nus.h>
#include <string.h>
#include "acquisition.h"
#include "storage/ctd_storage.h"

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
            sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static void adv_start(void)
{
    int rc = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), NULL, 0);

    printk(rc ? "BLE adv erreur %d\n" : "BLE: annonce en cours\n", rc);
}

static void on_connected(struct bt_conn *c, uint8_t err)
{
    printk("BLE: connecte (err %u)\n", err);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
    printk("BLE: deconnecte (raison %u)\n", reason);
    adv_start();   /* redevient visible */
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
};

static void nus_received(struct bt_conn *conn, const uint8_t *const data,
                         uint16_t len)
{
    char cmd[32];

    /* copie, retire \r \n éventuels */
    len = MIN(len, sizeof(cmd) - 1);
    memcpy(cmd, data, len);
    while (len > 0 && (cmd[len - 1] == '\r' || cmd[len - 1] == '\n')) {
        len--;
    }
    cmd[len] = '\0';

    printk("BLE RX: %s\n", cmd);

    if (strcmp(cmd, "start") == 0) {
        acquisition_trigger();
        bt_nus_send(conn, "OK start\n", 9);
    }else if (strcmp(cmd, "read") == 0) {
        ctd_storage_dump();
    
    } else {
        bt_nus_send(conn, "commande inconnue\n", 18);
    }
}

static struct bt_nus_cb nus_cb = {
    .received = nus_received,
};


int ble_start(void)
{
    int rc = bt_enable(NULL);
    rc = bt_nus_init(&nus_cb);
    if (rc) {
        return rc;
    }
    adv_start();
    return 0;
}