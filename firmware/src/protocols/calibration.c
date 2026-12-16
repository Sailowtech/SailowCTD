#include "calibration.h"

#include <zephyr/kernel.h>
#include <zephyr/console/console.h>
#include <zephyr/sys/printk.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>

#include "../sensors/sensor_profile.h"
#include "sensor_bus.h"

#define CAL_REPLY_TIMEOUT_MS  3000   /* max wait for the reply to a command */

/* ------------------------------------------------------------------ */
/* Keyboard input                                                      */
/* ------------------------------------------------------------------ */

size_t console_read_line(char *buf, size_t size)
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
        } else if (c >= 32 && c != 127 && pos < size - 1) {   /* >= 128: UTF-8 ("note") */
            buf[pos++] = (char)c;
            printk("%c", c);
        }
    }
}

/* Asks a question, returns true if the answer starts with o, O, y or Y */
static bool ask_yes_no(const char *question, const char *name)
{
    char answer[8];

    printk("%s %s? (y/n) ", question, name);
    console_read_line(answer, sizeof(answer));
    return answer[0] == 'o' || answer[0] == 'O' || answer[0] == 'y' || answer[0] == 'Y';
}

/* ------------------------------------------------------------------ */
/* The 4 step types                                                    */
/* ------------------------------------------------------------------ */

/* Prints values in milli-units (printk cannot print floats) */
static void print_values(const float *values, int count)
{
    for (int i = 0; i < count; i++) {
        int milli = (int)lroundf(values[i] * 1000.0f);
        const char *sign = (milli < 0) ? "-" : "";

        if (milli < 0) {
            milli = -milli;
        }
        printk(" %s%d.%03d", sign, milli / 1000, milli % 1000);
    }
}

/* CAL_MESSAGE: shows the instruction, waits for Enter. -ECANCELED on "q". */
static int step_message(const char *text)
{
    char answer[8];

    printk("\n* %s\n  [Enter = continue, q = cancel] ", text);
    console_read_line(answer, sizeof(answer));
    return (answer[0] == 'q' || answer[0] == 'Q') ? -ECANCELED : 0;
}

/* CAL_COMMAND: sends the command, shows the reply. Error = stop. */
static int step_command(const struct sensor_profile *p, const char *cmd)
{
    char reply[SENSOR_LINE_MAX];
    int rc = sensor_bus_command(p, cmd, reply, sizeof(reply), K_MSEC(CAL_REPLY_TIMEOUT_MS));

    if (rc != 0) {
        printk(">> %s: error %d\n", cmd, rc);
        return rc;
    }
    printk(">> %s -> %s\n", cmd, reply[0] ? reply : "OK");
    return 0;
}

/* CAL_MEASURE: 'count' measurements, one per second */
static int step_measure(const struct sensor_profile *p, uint32_t count)
{
    char reply[SENSOR_LINE_MAX];
    float values[16];

    for (uint32_t i = 0; i < count; i++) {
        int rc = sensor_bus_query(p, reply, sizeof(reply), K_MSEC(p->acq_timeout_ms));
        int n = (rc == 0) ? p->parse(reply, values, ARRAY_SIZE(values)) : rc;

        if (n > 0) {
            printk("   reading %u/%u:", (unsigned int)(i + 1), (unsigned int)count);
            print_values(values, n);
            printk("\n");
        } else {
            printk("   reading %u/%u: error %d\n", (unsigned int)(i + 1), (unsigned int)count, n);
        }
        k_msleep(1000);
    }
    return 0;
}

/* CAL_WAIT: waits 'seconds' seconds */
static int step_wait(uint32_t seconds)
{
    printk("   waiting %u s...\n", (unsigned int)seconds);
    k_msleep(seconds * 1000);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Calibrating one sensor, then all of them                            */
/* ------------------------------------------------------------------ */

static int calibrate_sensor(const struct sensor_profile *p)
{
    for (int i = 0; i < p->n_cal_steps; i++) {
        const struct cal_step *step = &p->cal_steps[i];
        int rc = 0;

        switch (step->type) {
        case CAL_STEP_MESSAGE: rc = step_message(step->text);          break;
        case CAL_STEP_COMMAND: rc = step_command(p, step->text);       break;
        case CAL_STEP_MEASURE: rc = step_measure(p, step->value);      break;
        case CAL_STEP_WAIT:    rc = step_wait(step->value);            break;
        }
        if (rc != 0) {
            return rc;   /* stop at the first error or cancellation */
        }
    }
    return 0;
}

void calibration_run(void)
{
    printk("=== Calibration ===\n");

    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];

        if (p->cal_steps == NULL) {
            printk("%s: no calibration procedure\n", p->name);
            continue;
        }
        if (!ask_yes_no("Calibrate", p->name)) {
            continue;
        }

        int rc = calibrate_sensor(p);

        if (rc == 0) {
            printk("\n%s: calibration done\n", p->name);
        } else if (rc == -ECANCELED) {
            printk("\n%s: calibration cancelled\n", p->name);
        } else {
            printk("\n%s: calibration aborted (error %d)\n", p->name, rc);
        }
    }
    printk("=== End ===\n");
}
