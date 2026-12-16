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
#include "protocols/rtc_clock.h"
#include "protocols/metadata.h"

#include <string.h>
#include <stdlib.h>

#define RAW_WAIT_MS  1500   /* total listening time after sending */

/* Sends raw text to the sensor and prints the reply */
static void send_raw(const struct sensor_profile *sp, const char *txt)
{
    if (sp->bus == SENSOR_BUS_I2C) {
        char resp[SENSOR_LINE_MAX];
        int rc = sensor_bus_i2c_query(sp, txt, resp, sizeof(resp), K_MSEC(RAW_WAIT_MS));

        if (rc == 0) {
            printk("<< %s\n", resp);
        } else {
            printk("<< error %d\n", rc);   /* expected for I2C,x / Baud,x / Sleep */
        }
        return;
    }

    if (sp->build_request) {
        /* checksum and end of line added by the sensor profile */
        char frame[SENSOR_LINE_MAX];
        size_t n = sp->build_request(txt, frame, sizeof(frame) - 1);

        if (n == 0) {
            printk("<< command too long\n");
            return;
        }
        frame[n] = '\0';
        if (sensor_bus_uart_send_raw(sp, frame, "") != 0) {
            printk("<< port unavailable\n");
            return;
        }
    } else {
        if (sensor_bus_uart_send_raw(sp, txt, sp->eol) != 0) {
            printk("<< port unavailable\n");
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
            /* ignored */
        } else if (b >= 32 && b < 127) {
            printk("%c", b);
        } else {
            printk("<%02X>", b);
        }
    }
    printk(got ? "\n" : "(nothing received)\n");
}

static void print_help(void)
{
    printk("Commands:\n"
           "  start [s]         starts an acquisition of s seconds (default %u, max %u)\n"
           "  stop              stops the running acquisition\n"
           "  read              prints the recorded measurements\n"
           "  reset             erases the measurements\n"
           "  cal               guided calibration\n"
           "  status            state of the SD card and the sensor buses\n"
           "  sensors           connected sensors: quantities, units, rate, channel\n"
           "  period [n ms]     lists the periods, or sets sensor n's period (0 = default)\n"
           "  time [date]       prints the clock, or sets it: time 2026-12-15 14:03:22 (UTC)\n"
           "  pos [lat lon]     position of the next acquisition: pos 46.5191 6.6323 (pos clear)\n"
           "  note [text]       note of the next acquisition, 64 bytes max (note clear)\n"
           "  help              this help\n"
           "  tx <n> <text>     sends raw text to sensor n:", ACQ_DEFAULT_S, ACQ_MAX_S);
    for (int i = 0; i < N_SENSORS; i++) {
        printk(" %d=%s", i, sensors[i]->name);
    }
    printk("\n");
}

/*
 * USB console (CDC ACM): boot messages are sent before the terminal is
 * open and get lost. We watch DTR (set by the terminal when it opens the
 * port) to print the welcome text again on every connection. Never
 * blocks: the board also boots without USB.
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
            return;                     /* console without DTR: nothing to do */
        }
        if (dtr && !prev) {
            k_msleep(300);              /* let the terminal finish opening the port */
            printk("\n=== CTD probe ===\n");
            report_status(printk);
            print_help();
            printk("> ");
        }
        prev = dtr;
        k_msleep(DTR_POLL_MS);
    }
#endif
}

/* 2048: report_status() queries the sensors (frame buffers on the stack) */
K_THREAD_DEFINE(dtr_tid, 2048, dtr_thread, NULL, NULL, NULL, 7, 0, SYS_FOREVER_MS);

int main(void)
{
    char cmd[96];           /* "note" + METADATA_NOTE_MAX bytes */

    console_init();
    ctd_storage_init(false);

    acquisition_start();   /* also initialises the sensor bus (UART + I2C) */
    ble_start();
    print_help();
    k_thread_start(dtr_tid);   /* reprints the welcome text when the terminal opens */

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
                printk("Stop requested\n");
            } else {
                printk("No acquisition running\n");
            }
        } else if (strcmp(cmd, "period") == 0 || strncmp(cmd, "period ", 7) == 0) {
            acquisition_period_command(cmd + 6, printk);
        } else if (strcmp(cmd, "time") == 0 || strncmp(cmd, "time ", 5) == 0) {
            rtc_clock_command(cmd + 4, printk);
        } else if (strcmp(cmd, "pos") == 0 || strncmp(cmd, "pos ", 4) == 0) {
            metadata_pos_command(cmd + 3, printk);
        } else if (strcmp(cmd, "note") == 0 || strncmp(cmd, "note ", 5) == 0) {
            metadata_note_command(cmd + 4, printk);
        } else if (strcmp(cmd, "cal") == 0) {
            if (!acquisition_reserve()) {
                printk("! acquisition running: stop it first (stop)\n");
            } else {
                calibration_run();
                acquisition_release();
            }
        } else if (strcmp(cmd, "reset") == 0) {
            printk("Erasing...\n");
            int rc = ctd_storage_erase();

            printk(rc ? "Error %d\n" : "Memory cleared\n", rc);
        } else if (strncmp(cmd, "tx ", 3) == 0) {
            char *e;
            long i = strtol(cmd + 3, &e, 10);

            if (e == cmd + 3 || *e != ' ' || i < 0 || i >= N_SENSORS) {
                printk("usage: tx <0|1> <text>\n");
            } else if (!acquisition_reserve()) {
                printk("! acquisition running: stop it first (stop)\n");
            } else {
                send_raw(sensors[i], e + 1);
                acquisition_release();
            }
        } else {
            printk("Unknown command (help = list of commands)\n");
        }
    }
}
