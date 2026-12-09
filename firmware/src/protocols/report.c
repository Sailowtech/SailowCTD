#include <zephyr/kernel.h>

#include "report.h"
#include "acquisition.h"
#include "../sensors/sensor_profile.h"
#include "sensor_bus.h"
#include "../storage/ctd_storage.h"

void report_status(report_out_t out)
{
    ctd_storage_print_status(out);
    sensor_bus_print_status(out, !acquisition_running());
}

void report_sensors(report_out_t out)
{
    out("--- capteurs: %d ---\n", N_SENSORS);
    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];
        int st = sensor_bus_check(i);   /* voie déjà prise par un autre capteur ? */

        if (st == 0) {
            st = sensor_bus_state(p->bus);
        }
        uint32_t mhz = p->acq_period_ms ? 1000000u / p->acq_period_ms : 0;   /* milli-Hz */

        out("capteur %d: %s\n", i, p->name);
        if (p->description) {
            out("  description: %s\n", p->description);
        }
        out("  voie: %s\n", sensor_bus_name(p->bus));
        if (p->bus == SENSOR_BUS_I2C) {
            out("  adresse: 0x%02x\n", p->i2c_addr);
            out("  delai_lecture_ms: %u\n", p->i2c_wait_ms);
        } else {
            out("  vitesse: %u bauds\n", p->baud);
        }
        if (st == 0) {
            out("  etat: OK\n");
        } else {
            out("  etat: ERREUR %d\n", st);
        }

        /* Le capteur répond-il vraiment ? Hors acquisition on l'interroge ;
         * pendant une acquisition on donne le résultat de sa dernière mesure. */
        if (st == 0) {
            char buf[16];

            if (!acquisition_running()) {
                sensor_bus_probe(i);
            }
            out("  presence: %s\n", sensor_bus_presence_str(i, buf, sizeof(buf)));
        }
        out("  periode_ms: %u\n", p->acq_period_ms);
        out("  frequence: %u.%03u Hz\n", mhz / 1000, mhz % 1000);
        out("  timeout_ms: %u\n", p->acq_timeout_ms);
        out("  requete: %s\n", (p->acq_cmd && p->acq_cmd[0]) ? p->acq_cmd : "(ecoute seule)");
        for (int f = 0; f < p->n_fields; f++) {
            out("  grandeur %d: %s|%s\n", f, p->fields[f].name, p->fields[f].unit);
        }
        out("  calibration: %u etape(s)\n", p->cal_steps ? p->n_cal_steps : 0);
    }
    out("--- fin capteurs ---\n");
}
