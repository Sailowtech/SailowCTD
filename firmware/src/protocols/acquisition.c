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

#define ACQ_MAX_FIELDS  16      /* champs max par réponse */
#define STOP_POLL_MS    100     /* réactivité de "stop" entre deux mesures */

static uint32_t acq_duration_ms = ACQ_DEFAULT_S * 1000;  /* fixée par acquisition_trigger() */
static atomic_t acq_running;    /* nombre de capteurs encore en acquisition,
                                 * ou ACQ_RESERVED : capteurs pris par cal / tx */
#define ACQ_RESERVED    (-1)
static atomic_t acq_stop;       /* demande d'arrêt */

/* Commande, période, timeout, bus, checksum et conversion : voir le profil du
 * capteur (sensors/<capteur>.c). Un thread d'acquisition par capteur. */

struct sample {
    uint16_t id;      /* CTD_ID(capteur, champ) */
    uint32_t t_ms;
    int32_t  value;   /* valeur * 1000 (ex: température en m°C) */
};

/* Messages de l'acquisition (mesures, début, fin, erreurs) : console USB et
 * téléphone ou page web connectés en Bluetooth. */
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

        if (sensor_bus_check(idx)) {
            /* port déjà pris par un autre capteur : signalé une fois, rien n'est mesuré */
            acq_log("! %s: ignore (voie deja utilisee, voir status)\n", p->name);
            acq_log("Acquisition terminee (%s)\n", p->name);
            atomic_dec(&acq_running);
            continue;
        }

        int64_t next = k_uptime_get();
        int64_t end  = next + acq_duration_ms;

        while (next < end && !atomic_get(&acq_stop)) {
            uint32_t t = k_uptime_get_32();
            int n = sensor_bus_query(p, resp, sizeof(resp), K_MSEC(p->acq_timeout_ms));

            if (n == 0) {
                n = p->parse(resp, vals, ACQ_MAX_FIELDS);   /* checksum + conversion */
                if (n > 0) {
                    /* une seule ligne "NOM: v1 v2 ..." : envoyée d'un bloc en BLE */
                    char line[SENSOR_LINE_MAX + 32];
                    size_t len = snprintk(line, sizeof(line), "%s:", p->name);

                    for (int f = 0; f < n && len < sizeof(line); f++) {
                        /* en milli-unités : garde le signe entre -1 et 0
                         * (-0.5 -> "-0.500") et arrondit sans "1.1000" */
                        int32_t milli = (int32_t)lroundf(vals[f] * 1000.0f);
                        uint32_t a = (milli < 0) ? -(uint32_t)milli : (uint32_t)milli;

                        len += snprintk(line + len, sizeof(line) - len, " %s%u.%03u",
                                        (milli < 0) ? "-" : "", a / 1000, a % 1000);
                    }
                    acq_log("%s\n", line);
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
                        acq_log("! file pleine, echantillon perdu\n");
                    }
                }
            } else {
                acq_log("! %s: erreur %d\n", p->name, n);
            }

            next += p->acq_period_ms;               /* pas de dérive */
            /* attente jusqu'à la prochaine mesure, interrompue par "stop" */
            for (int64_t now = k_uptime_get(); now < next && !atomic_get(&acq_stop);
                 now = k_uptime_get()) {
                k_msleep((int32_t)MIN(next - now, STOP_POLL_MS));
            }
        }
        acq_log(atomic_get(&acq_stop) ? "Acquisition arretee (%s)\n"
                                     : "Acquisition terminee (%s)\n", p->name);
        atomic_dec(&acq_running);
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
            acq_log("! stockage: erreur %d\n", rc);
        }
    }
}

/* Un thread d'acquisition par capteur de sensors[], créés au démarrage :
 * ajouter un capteur ne demande rien ici. */
#define ACQ_STACK_SIZE  2048
#define ACQ_PRIO        5
#define ACQ_MAX_SENSORS 16      /* 2 Ko de RAM par capteur */

BUILD_ASSERT(N_SENSORS >= 1 && N_SENSORS <= ACQ_MAX_SENSORS,
             "sensors[] : entre 1 et ACQ_MAX_SENSORS capteurs");
BUILD_ASSERT(N_SENSORS <= 0xFF, "CTD_ID code le capteur sur 8 bits");

K_THREAD_STACK_ARRAY_DEFINE(acq_stacks, N_SENSORS, ACQ_STACK_SIZE);
static struct k_thread acq_threads[N_SENSORS];

K_THREAD_DEFINE(store_tid, 3072, store_thread, NULL, NULL, NULL, 6, 0, SYS_FOREVER_MS);

void acquisition_start(void)
{
    int rc = sensor_bus_init();

    if (rc) {
        /* on continue : les capteurs sur les ports qui marchent sont acquis */
        acq_log("! bus capteurs: erreur %d\n", rc);
    }
    for (int i = 0; i < N_SENSORS; i++) {
        k_sem_init(&start_sem[i], 0, 1);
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

/* "start [s]" : lance tous les capteurs en même temps, pour duration_s secondes */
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
            acq_log("usage: start [secondes]  (1 a %u, defaut %u)\n", ACQ_MAX_S, ACQ_DEFAULT_S);
            return -EINVAL;
        }
    }

    int rc = acquisition_trigger((uint32_t)MIN(s, (unsigned long)ACQ_MAX_S + 1));

    if (rc == -EBUSY) {
        acq_log("! acquisition deja en cours (stop pour l'arreter)\n");
    } else if (rc == -EAGAIN) {
        acq_log("! capteurs occupes (calibration ou tx en cours), reessaie apres\n");
    } else if (rc == -EINVAL) {
        acq_log("! duree trop longue (max %u s)\n", ACQ_MAX_S);
    } else {
        acq_log("Acquisition lancee pour %u s\n", acq_duration_ms / 1000);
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
    return atomic_get(&acq_running) != 0;   /* réservé compris : capteurs occupés */
}

bool acquisition_reserve(void)
{
    return atomic_cas(&acq_running, 0, ACQ_RESERVED);
}

void acquisition_release(void)
{
    atomic_cas(&acq_running, ACQ_RESERVED, 0);
}
