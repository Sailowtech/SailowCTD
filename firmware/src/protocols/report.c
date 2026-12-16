#include <zephyr/kernel.h>
#include <zephyr/device.h>

#include "report.h"
#include "acquisition.h"
#include "../sensors/sensor_profile.h"
#include "sensor_bus.h"
#include "../storage/ctd_storage.h"
#include "rtc_clock.h"

void report_status(report_out_t out)
{
    ctd_storage_print_status(out);
    sensor_bus_print_status(out, !acquisition_running());
    rtc_clock_status(out);
}

void report_sensors(report_out_t out)
{
    out("--- sensors: %d ---\n", N_SENSORS);
    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];
        int st = sensor_bus_check(i);   /* channel already taken by another sensor? */

        if (st == 0) {
            st = sensor_bus_state(p->bus);
        }
        uint32_t period = acquisition_period(i);   /* may differ from the profile ("period") */
        uint32_t mhz = period ? 1000000u / period : 0;   /* milli-Hz */

        out("sensor %d: %s\n", i, p->name);
        if (p->description) {
            out("  description: %s\n", p->description);
        }
        out("  channel: %s\n", sensor_bus_name(p->bus));
        if (p->bus == SENSOR_BUS_I2C) {
            out("  address: 0x%02x\n", p->i2c_addr);
            out("  read_delay_ms: %u\n", p->i2c_wait_ms);
        } else {
            out("  baud: %u\n", p->baud);
        }
        if (st == 0) {
            out("  state: OK\n");
        } else {
            out("  state: ERROR %d\n", st);
        }

        /* Does the sensor really answer? Outside an acquisition we query it;
         * during an acquisition we report the result of its last measurement. */
        if (st == 0) {
            char buf[16];

            if (!acquisition_running()) {
                sensor_bus_probe(i);
            }
            out("  presence: %s\n", sensor_bus_presence_str(i, buf, sizeof(buf)));
        }
        out("  period_ms: %u\n", period);
        out("  default_period_ms: %u\n", p->acq_period_ms);
        out("  frequency: %u.%03u Hz\n", mhz / 1000, mhz % 1000);
        out("  timeout_ms: %u\n", p->acq_timeout_ms);

        bool measured;
        uint32_t reply = acquisition_reply_ms(i, &measured);

        if (reply) {
            out("  reply_ms: %u (%s)\n", reply, measured ? "measured" : "profile");
        }
        out("  request: %s\n", (p->acq_cmd && p->acq_cmd[0]) ? p->acq_cmd : "(listen only)");
        for (int f = 0; f < p->n_fields; f++) {
            out("  field %d: %s|%s\n", f, p->fields[f].name, p->fields[f].unit);
        }
        out("  calibration: %u step(s)\n", p->cal_steps ? p->n_cal_steps : 0);
    }
    out("--- end sensors ---\n");
}
