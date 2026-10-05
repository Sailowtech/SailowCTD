#include "acquisition.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <math.h>
#include "protocols/protocol.h"
#include "sensors/sensor_profile.h"
#include "sensors/conversion.h"
#include "storage/ctd_storage.h"

#define ACQ_CMD         "sdo"
#define ACQ_DURATION_MS 10000   /* durée totale d'une session */
#define ACQ_PERIOD_MS   500    /* 1 Hz : 10 mesures sur 10 s */
#define ACQ_TIMEOUT_MS  400     /* doit rester < ACQ_PERIOD_MS */



struct sample {
    uint32_t t_ms;
    int32_t  value;   /* valeur * 1000 (ex: température en m°C) */
};

K_SEM_DEFINE(acq_start_sem, 0, 1);   
K_MSGQ_DEFINE(sample_q, sizeof(struct sample), 32, 4);

static void acq_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    char resp[PROTO_LINE_MAX];

    while (1) {
        k_sem_take(&acq_start_sem, K_FOREVER);   /* attend "start" */

        int64_t next = k_uptime_get();
        int64_t end  = next + ACQ_DURATION_MS;

        while (next < end) {
            uint32_t t = k_uptime_get_32();
            int ret = protocol_send(active_sensor, ACQ_CMD);

            if (ret == 0) {
                ret = protocol_read_line(active_sensor, resp, sizeof(resp),
                                         K_MSEC(ACQ_TIMEOUT_MS));
            }

            if (ret == 0) {
                float v = conversion_parse_response(resp);

                if (!isnan(v)) {
                    struct sample s = { .t_ms = t,
                                        .value = (int32_t)lroundf(v * 1000.0f) };

                    /* file pleine : on jette le plus ancien */
                    if (k_msgq_put(&sample_q, &s, K_NO_WAIT) != 0) {
                        struct sample old;
                        k_msgq_get(&sample_q, &old, K_NO_WAIT);
                        k_msgq_put(&sample_q, &s, K_NO_WAIT);
                        printk("! file pleine, echantillon perdu\n");
                    }
                }
            } else {
                printk("! acquisition: erreur %d\n", ret);
            }

            next += ACQ_PERIOD_MS;               /* pas de dérive */
            k_sleep(K_TIMEOUT_ABS_MS(next));
        }
        printk("Acquisition terminee\n");
    }
}

static void store_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    struct sample s;

    while (1) {
        k_msgq_get(&sample_q, &s, K_FOREVER);
        int rc = ctd_storage_write(s.t_ms, s.value);

        if (rc) {
            printk("! stockage: erreur %d\n", rc);
        }
    }
}

K_THREAD_DEFINE(acq_tid,   2048, acq_thread,   NULL, NULL, NULL, 5, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(store_tid, 1536, store_thread, NULL, NULL, NULL, 6, 0, SYS_FOREVER_MS);

void acquisition_start(void)
{
    k_thread_start(store_tid);
    k_thread_start(acq_tid);
}

void acquisition_trigger(void)
{
    k_sem_give(&acq_start_sem);
}