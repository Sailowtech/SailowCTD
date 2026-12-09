#include "acquisition.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <math.h>
#include "protocols/sensor_bus.h"
#include "sensors/sensor_profile.h"
#include "storage/ctd_storage.h"

#define ACQ_DURATION_MS 10000   /* durée totale d'une session */
#define ACQ_MAX_FIELDS  16      /* champs max par réponse */

/* Commande, période, timeout, bus, checksum et conversion : voir le profil du
 * capteur (sensors/<capteur>.c). Un thread d'acquisition par capteur. */

struct sample {
    uint16_t id;      /* CTD_ID(capteur, champ) */
    uint32_t t_ms;
    int32_t  value;   /* valeur * 1000 (ex: température en m°C) */
};

static struct k_sem start_sem[N_SENSORS];   /* un "start" par capteur */
K_MSGQ_DEFINE(sample_q, sizeof(struct sample), 128, 4);

/* a = index du capteur dans sensors[] */
static void acq_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(b); ARG_UNUSED(c);

    const uint16_t idx = (uint16_t)(uintptr_t)a;
    const struct sensor_profile *p = sensors[idx];
    char resp[SENSOR_LINE_MAX];
    float vals[ACQ_MAX_FIELDS];

    while (1) {
        k_sem_take(&start_sem[idx], K_FOREVER);   /* attend "start" */

        int64_t next = k_uptime_get();
        int64_t end  = next + ACQ_DURATION_MS;

        while (next < end) {
            uint32_t t = k_uptime_get_32();
            int n = sensor_bus_query(p, resp, sizeof(resp), K_MSEC(p->acq_timeout_ms));

            if (n == 0) {
                n = p->parse(resp, vals, ACQ_MAX_FIELDS);   /* checksum + conversion */
                if (n > 0) {
                    printk("%s:", p->name);
                    for (int f = 0; f < n; f++) {
                        /* en milli-unités : garde le signe entre -1 et 0
                         * (-0.5 -> "-0.500") et arrondit sans "1.1000" */
                        int32_t milli = (int32_t)lroundf(vals[f] * 1000.0f);
                        uint32_t a = (milli < 0) ? -(uint32_t)milli : (uint32_t)milli;

                        printk(" %s%u.%03u", (milli < 0) ? "-" : "", a / 1000, a % 1000);
                    }
                    printk("\n");
                }
            }

            if (n > 0) {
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
                printk("! %s: erreur %d\n", p->name, n);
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
K_THREAD_DEFINE(store_tid, 3072, store_thread, NULL, NULL, NULL, 6, 0, SYS_FOREVER_MS);

void acquisition_start(void)
{
    int rc = sensor_bus_init();

    if (rc) {
        /* on continue : les capteurs sur les ports qui marchent sont acquis */
        printk("! bus capteurs: erreur %d\n", rc);
    }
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
