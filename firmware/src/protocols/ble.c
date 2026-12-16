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
#include "rtc_clock.h"
#include "metadata.h"

/*
 * Bluetooth LE: Nordic UART Service (NUS), same text as the USB console.
 * The phone or the web page (Web Bluetooth) sends a command by writing;
 * replies and acquisition messages (live measurements, start, end)
 * arrive as notifications, line by line.
 */

/* ------------------------------------------------------------------ */
/* Advertising and connection                                         */
/* ------------------------------------------------------------------ */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
            sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

/* Scan response: the NUS UUID, so the web page can filter for the probe */
static const struct bt_data sd[] = {
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_VAL),
};

static void adv_start(void)
{
    int rc = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

    if (rc == -EALREADY) {
        return;                       /* already advertising */
    }
    if (rc) {
        printk("BLE adv error %d\n", rc);
    } else {
        printk("BLE: advertising\n");
    }
}

/* Current connection (only one). conn_lock: held very briefly, just to
 * take a reference; on_disconnected() runs in the BLE thread. */
static struct bt_conn *cur_conn;
static K_MUTEX_DEFINE(conn_lock);

static void on_connected(struct bt_conn *c, uint8_t err)
{
    printk("BLE: connected (err %u)\n", err);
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
    printk("BLE: disconnected (reason %u)\n", reason);
    k_mutex_lock(&conn_lock, K_FOREVER);
    if (cur_conn == c) {
        bt_conn_unref(cur_conn);
        cur_conn = NULL;
    }
    k_mutex_unlock(&conn_lock);
    /* No advertising here: the connection is not released yet
     * (bt_le_adv_start would return -ENOMEM). See on_recycled(). */
}

/* Called when the connection object is released (after a disconnection or a
 * failed connection): we can become visible again. */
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
/* Sending                                                             */
/* ------------------------------------------------------------------ */

/* One whole line at a time: live measurements (acquisition threads)
 * and command replies do not get mixed up. */
static K_MUTEX_DEFINE(line_lock);

/* Sends n bytes in chunks of the max notification size (negotiated MTU,
 * at least 20 bytes). tries: 20 ms attempts if the TX buffers are
 * full. */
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

/* "Unsolicited" messages (live measurements, acquisition start and end):
 * ble_print() puts them in live_q without ever waiting, live_thread sends
 * them. A slow link or a long "read" therefore never delays the acquisition
 * threads: at worst some lines are lost (counted in live_lost). */
#define LIVE_LINE_MAX 128
K_MSGQ_DEFINE(live_q, LIVE_LINE_MAX, 16, 1);
static atomic_t live_lost;

void ble_print(const char *s)
{
    char msg[LIVE_LINE_MAX];
    size_t n;

    if (s == NULL || s[0] == '\0' || cur_conn == NULL) {
        return;                            /* nobody is listening */
    }
    n = strlen(s);
    if (n >= sizeof(msg)) {                /* truncated, but still a line */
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
            int n = snprintk(note, sizeof(note), "! BLE: %ld line(s) lost\n", (long)lost);

            (void)send_text(note, n, 10);
        }
    }
}

K_THREAD_DEFINE(live_tid, 1536, live_thread, NULL, NULL, NULL, 7, 0, 0);

/* Output for command replies, same signature as printk: the text is
 * buffered and sent line by line (report.c writes partial lines).
 * Used only by cmd_thread. */
static char line[128];
static size_t line_len;
static int line_err;

static void ble_flush(void)
{
    if (line_len && !line_err) {
        line_err = send_text(line, line_len, 50);
        k_msleep(20);            /* give the BLE stack some room (large "read") */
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
/* Commands: run in order by a dedicated thread, not in the receive    */
/* callback (internal BLE thread, which must never wait: it also       */
/* handles freeing the TX buffers).                                    */
/* ------------------------------------------------------------------ */

#define CMD_MAX 96      /* "note" + METADATA_NOTE_MAX bytes */
K_MSGQ_DEFINE(cmd_q, CMD_MAX, 4, 1);

static void ble_help(void)
{
    ble_out("BLE commands:\n");
    ble_out("  start [s]  starts an acquisition (default %u s, max %u s)\n",
            ACQ_DEFAULT_S, ACQ_MAX_S);
    ble_out("  stop       stops the acquisition\n");
    ble_out("  read       measurements recorded on the SD card\n");
    ble_out("  reset      erases the measurements\n");
    ble_out("  status     state of the SD card, the buses and the sensors\n");
    ble_out("  sensors    one sheet per sensor\n");
    ble_out("  period [n ms]  lists or sets the periods (0 = default)\n");
    ble_out("  time [date]    prints or sets the clock (UTC)\n");
    ble_out("  pos [lat lon]  position of the next acquisition (pos clear)\n");
    ble_out("  note [text]    note of the next acquisition, %u bytes max (note clear)\n",
            METADATA_NOTE_MAX);
    ble_out("  help       this help\n");
    ble_out("(calibration and tx: through the USB console)\n");
}

static void run_command(const char *cmd)
{
    if (strcmp(cmd, "start") == 0 || strncmp(cmd, "start ", 6) == 0) {
        /* reply ("Acquisition started for N s"...) sent by acquisition.c */
        acquisition_command(cmd + 5);
    } else if (strcmp(cmd, "stop") == 0) {
        acquisition_stop();
        ble_out("OK stop\n");
    } else if (strcmp(cmd, "read") == 0) {
        ctd_storage_dump(ble_out);           /* same format as the USB console */
    } else if (strcmp(cmd, "reset") == 0) {
        ble_out("Erasing...\n");
        ble_flush();
        int rc = ctd_storage_erase();

        if (rc) {
            ble_out("Error %d\n", rc);
        } else {
            ble_out("Memory cleared\n");
        }
    } else if (strcmp(cmd, "status") == 0) {
        report_status(ble_out);
    } else if (strcmp(cmd, "sensors") == 0) {
        report_sensors(ble_out);
    } else if (strcmp(cmd, "period") == 0 || strncmp(cmd, "period ", 7) == 0) {
        acquisition_period_command(cmd + 6, ble_out);
    } else if (strcmp(cmd, "time") == 0 || strncmp(cmd, "time ", 5) == 0) {
        rtc_clock_command(cmd + 4, ble_out);
    } else if (strcmp(cmd, "pos") == 0 || strncmp(cmd, "pos ", 4) == 0) {
        metadata_pos_command(cmd + 3, ble_out);
    } else if (strcmp(cmd, "note") == 0 || strncmp(cmd, "note ", 5) == 0) {
        metadata_note_command(cmd + 4, ble_out);
    } else if (strcmp(cmd, "help") == 0) {
        ble_help();
    } else {
        ble_out("Unknown command (help = list of commands)\n");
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
            printk("BLE: send aborted (%d)\n", line_err);
        }
    }
}

/* report_status() queries the sensors: frame buffers on the stack */
K_THREAD_DEFINE(cmd_tid, 3072, cmd_thread, NULL, NULL, NULL, 7, 0, 0);

/* ------------------------------------------------------------------ */
/* Receiving commands (Nordic UART Service)                           */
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

    /* "stop" acts immediately, even during a long "read" */
    if (strcmp(cmd, "stop") == 0) {
        acquisition_stop();
    }
    if (k_msgq_put(&cmd_q, cmd, K_NO_WAIT) != 0) {
        static const char busy[] = "! busy, try again\n";

        bt_nus_send(conn, busy, sizeof(busy) - 1);
    }
}

static struct bt_nus_cb nus_cb = {
    .received = nus_received,
};

/* ------------------------------------------------------------------ */
/* Startup                                                            */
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
