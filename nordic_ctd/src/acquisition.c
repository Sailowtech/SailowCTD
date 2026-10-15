#include "acquisition.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <math.h>
#include "protocols/protocol.h"
#include "sensors/sensor_profile.h"
#include "sensors/conversion.h"
#include "storage/ctd_storage.h"

#define ACQ_DURATION_MS 10000   /* durée totale d'une session */
#define ACQ_MAX_FIELDS  16      /* champs max par réponse */

/* Commande, période, timeout et bus dépendent du capteur : voir son profil
 * (sensors/<capteur>.c). Un thread d'acquisition par capteur (table sensors[]). */

struct sample {
    uint16_t id;      /* CTD_ID(capteur, champ) */
    uint32_t t_ms;
    int32_t  value;   /* valeur * 1000 (ex: température en m°C) */
};

static struct k_sem start_sem[N_SENSORS];   /* un "start" par capteur */
K_MSGQ_DEFINE(sample_q, sizeof(struct sample), 128, 4);

/* Interroge le capteur via le bus de son profil (UART ou I2C). 0 si OK. */
static int sensor_query(const struct sensor_profile *p, char *resp, size_t size)
{
    k_timeout_t timeout = K_MSEC(p->acq_timeout_ms);

    switch (p->bus) {
    case SENSOR_BUS_I2C:
        return protocol_i2c_query(p, p->acq_cmd, resp, size, timeout);

    case SENSOR_BUS_UART:
    default: {
        int ret = protocol_send(p, p->acq_cmd);

        if (ret == 0) {
            ret = protocol_read_line(p, resp, size, timeout);
        }
        return ret;
    }
    }
}

/* a = index du capteur dans sensors[] */
static void acq_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(b); ARG_UNUSED(c);

    const uint16_t idx = (uint16_t)(uintptr_t)a;
    const struct sensor_profile *p = sensors[idx];
    char resp[PROTO_LINE_MAX];
    float vals[ACQ_MAX_FIELDS];

    while (1) {
        k_sem_take(&start_sem[idx], K_FOREVER);   /* attend "start" */

        int64_t next = k_uptime_get();
        int64_t end  = next + ACQ_DURATION_MS;

        while (next < end) {
            uint32_t t = k_uptime_get_32();
            int ret = sensor_query(p, resp, sizeof(resp));

            if (ret == 0) {
                int n = conversion_parse_response(p, resp, vals, ACQ_MAX_FIELDS);

                /* un enregistrement par champ, même t_ms */
                for (int f = 0; f < n; f++) {
                    struct sample s = { .id = CTD_ID(idx, f),
                                        .t_ms = t,
                                        .value = (int32_t)lroundf(vals[f] * 1000.0f) };

                    /* file pleine : on jette le plus ancien */
                    if (k_msgq_put(&sample_q, &s, K_NO_WAIT) != 0) {
                        struct sample old;
                        k_msgq_get(&sample_q, &old, K_NO_WAIT);
                        k_msgq_put(&sample_q, &s, K_NO_WAIT);
                        printk("! file pleine, echantillon perdu\n");
                    }
                }
            } else {
                printk("! %s: erreur %d\n", p->name, ret);
            }

            next += p->acq_period_ms;               /* pas de dérive */
            k_sleep(K_TIMEOUT_ABS_MS(next));
        }
        printk("Acquisition terminee (%s)\n", p->name);
    }
}

static void store_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    struct sample s;

    while (1) {
        k_msgq_get(&sample_q, &s, K_FOREVER);
        int rc = ctd_storage_write(s.id, s.t_ms, s.value);

        if (rc) {
            printk("! stockage: erreur %d\n", rc);
        }
    }
}

K_THREAD_DEFINE(acq0_tid,  2048, acq_thread,   (void *)0, NULL, NULL, 5, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(acq1_tid,  2048, acq_thread,   (void *)1, NULL, NULL, 5, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(store_tid, 1536, store_thread, NULL, NULL, NULL, 6, 0, SYS_FOREVER_MS);

void acquisition_start(void)
{
    for (int i = 0; i < N_SENSORS; i++) {
        k_sem_init(&start_sem[i], 0, 1);
    }
    k_thread_start(store_tid);
    k_thread_start(acq0_tid);
    k_thread_start(acq1_tid);
}

/* "start" : lance les deux acquisitions en même temps */
void acquisition_trigger(void)
{
    for (int i = 0; i < N_SENSORS; i++) {
        k_sem_give(&start_sem[i]);
    }
}
