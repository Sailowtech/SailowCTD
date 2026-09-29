#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <stdlib.h>

#define BAR30_PERIOD_MS  100
#define EZO_DELAY_MS     1000   /* > temps de conversion (600 ms à 1,2 s) */

static const struct device *i2c_dev = DEVICE_DT_GET(DT_ALIAS(ctd_i2c));
static const struct device *bar30   = DEVICE_DT_GET(DT_ALIAS(ctd_bar30));

typedef struct {
    const char *name;
    uint8_t     addr;
    bool        pending;
    int64_t     t_cmd;
} ezo_t;

static ezo_t ezo[] = {
    { "EC",  0x64 },
    { "RTD", 0x66 },
    { "DO",  0x61 },
};

/* ---- Bar30 ---- */
static void bar30_read(void)
{
    struct sensor_value p, t;

    if (sensor_sample_fetch(bar30) < 0) return;
    sensor_channel_get(bar30, SENSOR_CHAN_PRESS, &p);
    sensor_channel_get(bar30, SENSOR_CHAN_AMBIENT_TEMP, &t);
    printk("[BAR30] P=%.3f kPa  T=%.2f C\n",
           sensor_value_to_double(&p), sensor_value_to_double(&t));
}

/* ---- EZO : machine à états non bloquante ---- */
static void ezo_step(ezo_t *e)
{
    int64_t now = k_uptime_get();

    if (!e->pending) {
        uint8_t cmd[] = { 'R' };
        if (i2c_write(i2c_dev, cmd, sizeof(cmd), e->addr) == 0) {
            e->t_cmd = now;
            e->pending = true;
        }
    } else if (now - e->t_cmd >= EZO_DELAY_MS) {
        uint8_t buf[16] = {0};
        if (i2c_read(i2c_dev, buf, sizeof(buf), e->addr) == 0 && buf[0] == 1) {
            printk("[EZO-%s] %.3f\n", e->name, atof((char *)&buf[1]));
        }
        e->pending = false;
    }
}

/* ---- Thread acquisition ---- */
#define STACK_SZ 2048
K_THREAD_STACK_DEFINE(acquire_stack, STACK_SZ);
static struct k_thread acquire_thr;

static void acquire_task(void *a, void *b, void *c)
{
    int64_t t_bar30 = 0;

    while (1) {
        int64_t now = k_uptime_get();

        if (now - t_bar30 >= BAR30_PERIOD_MS) {
            bar30_read();
            t_bar30 = now;
        }
        for (int i = 0; i < ARRAY_SIZE(ezo); i++) {
            ezo_step(&ezo[i]);
        }
        k_msleep(10);
    }
}

int main(void)
{
    if (!device_is_ready(i2c_dev) || !device_is_ready(bar30)) {
        printk("I2C ou Bar30 non prêt\n");
        return -1;
    }

    k_thread_create(&acquire_thr, acquire_stack, STACK_SZ,
                    acquire_task, NULL, NULL, NULL, 5, 0, K_NO_WAIT);
    k_thread_name_set(&acquire_thr, "acquire");
    return 0;
}