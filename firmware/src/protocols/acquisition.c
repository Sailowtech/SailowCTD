#include "acquisition.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <stdlib.h>
#include <math.h>
#include <stdarg.h>
#include "ble.h"
#include "sensor_bus.h"
#include "../sensors/sensor_profile.h"
#include "../storage/ctd_storage.h"
#include "rtc_clock.h"
#include "metadata.h"

#define ACQ_MAX_FIELDS  16      /* max fields per reply */
#define STOP_POLL_MS    100     /* how fast "stop" reacts between two measurements */

static uint32_t acq_duration_ms = ACQ_DEFAULT_S * 1000;  /* set by acquisition_trigger() */
static atomic_t acq_running;    /* number of sensors still acquiring,
                                 * or ACQ_RESERVED: sensors taken by cal / tx */
#define ACQ_RESERVED    (-1)
static atomic_t acq_stop;       /* stop request */

/* Command, period, timeout, bus, checksum and conversion: see the sensor
 * profile (sensors/<sensor>.c). One acquisition thread per sensor. */

/* Period of each sensor: the profile's acq_period_ms at boot, can be changed
 * with the "period" command between two acquisitions (RAM only). */
static uint32_t period_ms[N_SENSORS];

/* End-of-acquisition report ("stats" lines), to check the acquisition:
 * per sensor, filled only by its own acquisition thread. */
struct acq_stats {
    uint32_t requests;       /* requests sent */
    uint32_t ok;             /* valid replies (stored) */
    uint32_t timeouts;       /* no reply within acq_timeout_ms */
    uint32_t errors;         /* other errors (bus, checksum, parse) */
    uint32_t late;           /* time slots skipped because a request overran its period */
    uint32_t reply_min_ms;   /* request -> complete reply, valid replies only */
    uint32_t reply_max_ms;
    uint64_t reply_sum_ms;
};
static struct acq_stats stats[N_SENSORS];

/* Longest valid reply of each sensor in its last acquisition (0 = never
 * measured, the profile's reply_ms is used instead): lets the "period"
 * command warn about a period shorter than the sensor's reply time. Written
 * by the sensor's thread, read by "period" only while no acquisition runs. */
static uint32_t last_reply_ms[N_SENSORS];

/* Storage side, shared by every sensor (reset by acquisition_trigger()). */
static atomic_t st_writes;      /* values written to the SD card */
static atomic_t st_errors;      /* failed writes */
static atomic_t st_write_max;   /* longest write, in ms (fs_sync included) */
static atomic_t st_queue_peak;  /* most values waiting in sample_q at once */
static atomic_t st_lost;        /* values dropped because sample_q was full */
static atomic_t st_queued;      /* values put in sample_q and not dropped */
static atomic_t acq_left;       /* sensors not finished yet (the last one prints
                                 * the storage report) */

/* Real time at the start of the acquisition (DS3231): written to the SD card
 * as a time record, and compared with the end to measure how far the board's
 * uptime drifted from the clock ("stats clock" line). */
static bool    clk_start_ok;
static int64_t clk_start_unix;
static int64_t clk_start_ms;

/* *a = max(*a, v), safe when several threads update it */
static void atomic_max(atomic_t *a, atomic_val_t v)
{
    atomic_val_t old;

    do {
        old = atomic_get(a);
        if (v <= old) {
            return;
        }
    } while (!atomic_cas(a, old, v));
}

struct sample {
    uint16_t id;      /* CTD_ID(sensor, field) */
    uint32_t t_ms;
    int32_t  value;   /* value * 1000 (e.g. temperature in m°C) */
};

/* Acquisition messages (measurements, start, end, errors): USB console and
 * phone or web page connected over Bluetooth. */
static void acq_log(const char *fmt, ...)
{
    char buf[160];
    va_list ap;

    va_start(ap, fmt);
    vsnprintk(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printk("%s", buf);
    ble_print(buf);
}

static struct k_sem start_sem[N_SENSORS];   /* one "start" per sensor */
K_MSGQ_DEFINE(sample_q, sizeof(struct sample), 128, 4);

static void print_sensor_stats(int idx)
{
    const struct acq_stats *s = &stats[idx];

    if (s->ok) {
        acq_log("stats %s: requests=%u ok=%u timeouts=%u errors=%u late=%u "
                "reply_ms=%u/%u/%u period_ms=%u\n",
                sensors[idx]->name, s->requests, s->ok, s->timeouts, s->errors, s->late,
                s->reply_min_ms, (uint32_t)(s->reply_sum_ms / s->ok), s->reply_max_ms,
                period_ms[idx]);
    } else {
        acq_log("stats %s: requests=%u ok=0 timeouts=%u errors=%u late=%u "
                "reply_ms=-/-/- period_ms=%u\n",
                sensors[idx]->name, s->requests, s->timeouts, s->errors, s->late,
                period_ms[idx]);
    }
}

/* Called by the last sensor to finish: waits (2 s max) until every queued
 * value is written, then prints the storage report. */
static void print_storage_stats(void)
{
    for (int i = 0; i < 200; i++) {
        if (atomic_get(&st_writes) + atomic_get(&st_errors) >= atomic_get(&st_queued)) {
            break;
        }
        k_msleep(10);
    }
    acq_log("stats storage: writes=%d errors=%d write_ms_max=%d queue_peak=%d/%u lost=%d\n",
            (int)atomic_get(&st_writes), (int)atomic_get(&st_errors),
            (int)atomic_get(&st_write_max), (int)atomic_get(&st_queue_peak),
            k_msgq_num_free_get(&sample_q) + k_msgq_num_used_get(&sample_q),
            (int)atomic_get(&st_lost));
}

/* Called by the last sensor to finish: end time record, and the drift of the
 * board's uptime (32 kHz crystal) against the DS3231 over the acquisition. */
static void print_clock_stats(void)
{
    int64_t unix_s, ms;
    char t0[24], t1[24];

    if (!clk_start_ok || rtc_clock_sync(&unix_s, &ms) != 0) {
        return;
    }
    ctd_storage_write_time((uint32_t)ms, unix_s);
    rtc_clock_format(clk_start_unix, 'T', t0, sizeof(t0));
    rtc_clock_format(unix_s, 'T', t1, sizeof(t1));
    /* > 0: the uptime counted more time than the clock */
    acq_log("stats clock: start=%sZ end=%sZ uptime_drift_ms=%d\n", t0, t1,
            (int)((ms - clk_start_ms) - (unix_s - clk_start_unix) * 1000));
}

/* End of a sensor's acquisition: its report, then the end line (read by
 * ctd_interface.html), then the storage report if it is the last one. */
static void finish_sensor(int idx, bool measured)
{
    if (measured) {
        print_sensor_stats(idx);
    }
    acq_log(atomic_get(&acq_stop) ? "Acquisition stopped (%s)\n"
                                 : "Acquisition finished (%s)\n", sensors[idx]->name);
    if (atomic_dec(&acq_left) == 1) {
        print_clock_stats();
        print_storage_stats();
    }
    atomic_dec(&acq_running);
}

/* a = index of the sensor in sensors[] */
static void acq_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(b); ARG_UNUSED(c);

    const uint16_t idx = (uint16_t)(uintptr_t)a;
    const struct sensor_profile *p = sensors[idx];
    char resp[SENSOR_LINE_MAX];
    float vals[ACQ_MAX_FIELDS];

    while (1) {
        k_sem_take(&start_sem[idx], K_FOREVER);   /* wait for "start" */

        if (sensor_bus_check(idx)) {
            /* port already taken by another sensor: reported once, nothing is measured */
            acq_log("! %s: ignored (channel already in use, see status)\n", p->name);
            finish_sensor(idx, false);
            continue;
        }

        struct acq_stats *st = &stats[idx];
        const uint32_t period = period_ms[idx];   /* cannot change while running */
        int64_t next = k_uptime_get();
        int64_t end  = next + acq_duration_ms;

        *st = (struct acq_stats){ .reply_min_ms = UINT32_MAX };

        while (next < end && !atomic_get(&acq_stop)) {
            uint32_t t = k_uptime_get_32();
            int n = sensor_bus_query(p, resp, sizeof(resp), K_MSEC(p->acq_timeout_ms));
            uint32_t reply_ms = k_uptime_get_32() - t;

            st->requests++;
            if (n == -ETIMEDOUT) {
                st->timeouts++;
            }
            if (n == 0) {
                n = p->parse(resp, vals, ACQ_MAX_FIELDS);   /* checksum + conversion */
                if (n > 0) {
                    /* a single line "NAME: v1 v2 ...": sent in one piece over BLE */
                    char line[SENSOR_LINE_MAX + 32];
                    size_t len = snprintk(line, sizeof(line), "%s:", p->name);

                    for (int f = 0; f < n && len < sizeof(line); f++) {
                        /* in milli-units: keeps the sign between -1 and 0
                         * (-0.5 -> "-0.500") and rounds without "1.1000" */
                        int32_t milli = (int32_t)lroundf(vals[f] * 1000.0f);
                        uint32_t a = (milli < 0) ? -(uint32_t)milli : (uint32_t)milli;

                        len += snprintk(line + len, sizeof(line) - len, " %s%u.%03u",
                                        (milli < 0) ? "-" : "", a / 1000, a % 1000);
                    }
                    acq_log("%s\n", line);
                }
            }

            if (n > 0) {
                st->ok++;
                st->reply_sum_ms += reply_ms;
                st->reply_min_ms = MIN(st->reply_min_ms, reply_ms);
                st->reply_max_ms = MAX(st->reply_max_ms, reply_ms);
                last_reply_ms[idx] = st->reply_max_ms;

                /* one record per field, same t_ms */
                for (int f = 0; f < n; f++) {
                    struct sample s = { .id = CTD_ID(idx, f),
                                        .t_ms = t,
                                        .value = (int32_t)lroundf(vals[f] * 1000.0f) };

                    /* queue full: drop the oldest */
                    if (k_msgq_put(&sample_q, &s, K_NO_WAIT) != 0) {
                        struct sample old;

                        if (k_msgq_get(&sample_q, &old, K_NO_WAIT) == 0) {
                            atomic_dec(&st_queued);
                            atomic_inc(&st_lost);
                        }
                        k_msgq_put(&sample_q, &s, K_NO_WAIT);
                        acq_log("! queue full, sample lost\n");
                    }
                    atomic_inc(&st_queued);
                    atomic_max(&st_queue_peak, (atomic_val_t)k_msgq_num_used_get(&sample_q));
                }
            } else {
                if (n != -ETIMEDOUT) {
                    st->errors++;
                }
                acq_log("! %s: error %d\n", p->name, n);
            }

            next += period;                         /* no drift */
            /* Request longer than the period: skip the missed time slots (counted
             * as "late") instead of firing the next requests back to back. */
            int64_t now = k_uptime_get();

            if (now > next) {
                int64_t missed = (now - next) / period + 1;

                next += missed * period;
                st->late += (uint32_t)missed;
            }
            /* wait until the next measurement, interrupted by "stop" */
            for (; now < next && !atomic_get(&acq_stop); now = k_uptime_get()) {
                k_msleep((int32_t)MIN(next - now, STOP_POLL_MS));
            }
        }
        finish_sensor(idx, true);
    }
}

static void store_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    struct sample s;

    while (1) {
        k_msgq_get(&sample_q, &s, K_FOREVER);
        uint32_t t0 = k_uptime_get_32();
        int rc = ctd_storage_write(s.id, s.t_ms, s.value);

        atomic_max(&st_write_max, (atomic_val_t)(k_uptime_get_32() - t0));
        if (rc) {
            atomic_inc(&st_errors);
            acq_log("! storage: error %d\n", rc);
        } else {
            atomic_inc(&st_writes);
        }
    }
}

/* One acquisition thread per sensor in sensors[], created at boot:
 * adding a sensor needs no change here. */
#define ACQ_STACK_SIZE  2048
#define ACQ_PRIO        5
#define ACQ_MAX_SENSORS 16      /* 2 KB of RAM per sensor */

BUILD_ASSERT(N_SENSORS >= 1 && N_SENSORS <= ACQ_MAX_SENSORS,
             "sensors[]: between 1 and ACQ_MAX_SENSORS sensors");
BUILD_ASSERT(N_SENSORS < 0xFF, "CTD_ID stores the sensor on 8 bits (0xFF: time record)");

K_THREAD_STACK_ARRAY_DEFINE(acq_stacks, N_SENSORS, ACQ_STACK_SIZE);
static struct k_thread acq_threads[N_SENSORS];

K_THREAD_DEFINE(store_tid, 3072, store_thread, NULL, NULL, NULL, 6, 0, SYS_FOREVER_MS);

void acquisition_start(void)
{
    int rc = sensor_bus_init();

    if (rc) {
        /* carry on: sensors on working ports are still acquired */
        acq_log("! sensor bus: error %d\n", rc);
    }
    for (int i = 0; i < N_SENSORS; i++) {
        k_sem_init(&start_sem[i], 0, 1);
        period_ms[i] = sensors[i]->acq_period_ms;
    }
    k_thread_start(store_tid);
    for (int i = 0; i < N_SENSORS; i++) {
        k_tid_t tid = k_thread_create(&acq_threads[i], acq_stacks[i],
                                      K_THREAD_STACK_SIZEOF(acq_stacks[i]),
                                      acq_thread, (void *)(uintptr_t)i, NULL, NULL,
                                      ACQ_PRIO, 0, K_NO_WAIT);

        k_thread_name_set(tid, sensors[i]->name);
    }
}

/* "start [s]": starts every sensor at once, for duration_s seconds */
int acquisition_trigger(uint32_t duration_s)
{
    if (duration_s == 0) {
        duration_s = ACQ_DEFAULT_S;
    }
    if (duration_s > ACQ_MAX_S) {
        return -EINVAL;
    }
    if (!atomic_cas(&acq_running, 0, N_SENSORS)) {
        return (atomic_get(&acq_running) == ACQ_RESERVED) ? -EAGAIN : -EBUSY;
    }
    acq_duration_ms = duration_s * 1000;
    atomic_clear(&acq_stop);

    /* real time of the start (waits for the next second, up to 1 s) */
    clk_start_ok = (rtc_clock_sync(&clk_start_unix, &clk_start_ms) == 0);
    if (clk_start_ok) {
        ctd_storage_write_time((uint32_t)clk_start_ms, clk_start_unix);
    } else {
        acq_log("! clock not set: measurements timed from boot only (set it: time)\n");
    }
    /* start record, then the position and note set with "pos" / "note" */
    metadata_write(clk_start_ok ? (uint32_t)clk_start_ms : k_uptime_get_32(), duration_s);

    atomic_set(&acq_left, N_SENSORS);
    atomic_clear(&st_writes);
    atomic_clear(&st_errors);
    atomic_clear(&st_write_max);
    atomic_clear(&st_queue_peak);
    atomic_clear(&st_lost);
    atomic_clear(&st_queued);
    for (int i = 0; i < N_SENSORS; i++) {
        k_sem_give(&start_sem[i]);
    }
    return 0;
}

int acquisition_command(const char *arg)
{
    char *end;
    unsigned long s = 0;

    while (*arg == ' ') {
        arg++;
    }
    if (*arg != '\0') {
        s = strtoul(arg, &end, 10);
        while (*end == ' ') {
            end++;
        }
        if (end == arg || *end != '\0' || s == 0) {
            acq_log("usage: start [seconds]  (1 to %u, default %u)\n", ACQ_MAX_S, ACQ_DEFAULT_S);
            return -EINVAL;
        }
    }

    int rc = acquisition_trigger((uint32_t)MIN(s, (unsigned long)ACQ_MAX_S + 1));

    if (rc == -EBUSY) {
        acq_log("! acquisition already running (stop to end it)\n");
    } else if (rc == -EAGAIN) {
        acq_log("! sensors busy (calibration or tx running), try again later\n");
    } else if (rc == -EINVAL) {
        acq_log("! duration too long (max %u s)\n", ACQ_MAX_S);
    } else {
        acq_log("Acquisition started for %u s\n", acq_duration_ms / 1000);
    }
    return rc;
}

void acquisition_stop(void)
{
    if (atomic_get(&acq_running) > 0) {
        atomic_set(&acq_stop, 1);
    }
}

bool acquisition_running(void)
{
    return atomic_get(&acq_running) != 0;   /* reserved counts too: sensors busy */
}

bool acquisition_reserve(void)
{
    return atomic_cas(&acq_running, 0, ACQ_RESERVED);
}

void acquisition_release(void)
{
    atomic_cas(&acq_running, ACQ_RESERVED, 0);
}

uint32_t acquisition_period(int idx)
{
    return (idx >= 0 && idx < N_SENSORS) ? period_ms[idx] : 0;
}

uint32_t acquisition_reply_ms(int idx, bool *measured)
{
    if (idx < 0 || idx >= N_SENSORS) {
        *measured = false;
        return 0;
    }
    *measured = (last_reply_ms[idx] != 0);
    return *measured ? last_reply_ms[idx] : sensors[idx]->reply_ms;
}

int acquisition_set_period(int idx, uint32_t ms)
{
    if (idx < 0 || idx >= N_SENSORS) {
        return -EINVAL;
    }
    if (ms == 0) {
        ms = sensors[idx]->acq_period_ms;
    }
    if (ms < ACQ_PERIOD_MIN_MS || ms > ACQ_PERIOD_MAX_MS) {
        return -EINVAL;
    }
    /* reserve the sensors so that "start" cannot begin during the change */
    if (!acquisition_reserve()) {
        return -EBUSY;
    }
    period_ms[idx] = ms;
    acquisition_release();
    return 0;
}

int acquisition_period_command(const char *arg, void (*out)(const char *fmt, ...))
{
    char *end;

    while (*arg == ' ') {
        arg++;
    }
    if (*arg == '\0') {
        for (int i = 0; i < N_SENSORS; i++) {
            out("period %d %s: %u ms (default %u ms)\n", i, sensors[i]->name,
                period_ms[i], sensors[i]->acq_period_ms);
        }
        return 0;
    }

    long idx = strtol(arg, &end, 10);
    unsigned long ms = 0;
    bool ok = (end != arg && *end == ' ');

    if (ok) {
        const char *num = end;

        ms = strtoul(num, &end, 10);
        while (*end == ' ') {
            end++;
        }
        ok = (end != num && *end == '\0');
    }
    if (!ok || idx < 0 || idx >= N_SENSORS) {
        out("usage: period [<n> <ms>]  (n = 0..%d, ms = %u to %u, 0 = default)\n",
            N_SENSORS - 1, ACQ_PERIOD_MIN_MS, ACQ_PERIOD_MAX_MS);
        return -EINVAL;
    }

    int rc = acquisition_set_period((int)idx, ms > ACQ_PERIOD_MAX_MS ? UINT32_MAX : (uint32_t)ms);

    if (rc == -EBUSY) {
        out("! period: sensors busy (acquisition, calibration or tx), stop first\n");
    } else if (rc) {
        out("! period: %lu ms out of range (%u to %u ms, 0 = default)\n",
            ms, ACQ_PERIOD_MIN_MS, ACQ_PERIOD_MAX_MS);
    } else {
        uint32_t mhz = 1000000u / period_ms[idx];

        out("Period %s: %u ms (%u.%03u Hz)\n", sensors[idx]->name, period_ms[idx],
            mhz / 1000, mhz % 1000);

        /* Period shorter than the reply time: every request overruns its
         * slot, and the next slots are skipped ("late" in the stats). */
        bool measured;
        uint32_t reply = acquisition_reply_ms((int)idx, &measured);
        uint32_t period = period_ms[idx];

        if (reply != 0 && reply >= period) {
            uint32_t real = (reply / period + 1) * period;   /* see "late" in the loop */
            uint32_t min_ms = ROUND_UP(reply + reply / 10, 10); /* reply + 10 % */

            out("! warning: %s replies in %s%u ms (%s): with %u ms, it will measure "
                "only every %u ms. Use at least %u ms.\n",
                sensors[idx]->name, measured ? "up to " : "about ", reply,
                measured ? "last acquisition" : "sensor profile",
                period, real, min_ms);
        }
    }
    return rc;
}
