#ifndef RTC_CLOCK_H
#define RTC_CLOCK_H

/*
 * DS3231 real-time clock (module on the RTC_DS3231 connector, sensor I2C
 * bus, address 0x68), kept running by its coin cell (CR1220).
 * The clock holds UTC. Times are Unix seconds (since 1970-01-01 UTC);
 * the DS3231 covers the years 2000 to 2099.
 */

#include <stddef.h>
#include <stdint.h>
#include "report.h"

/* Reads the time. 0 on success, -ENODEV if the clock does not answer,
 * -ENODATA if its time is not set (never set, or lost without a coin cell). */
int rtc_clock_get(int64_t *unix_s);

/* Waits for the next seconds tick (up to 1.1 s) and returns the time
 * at that tick together with k_uptime_get() at the same moment, to within
 * a few ms: links the board's uptime to the real time. Same errors as
 * rtc_clock_get(), plus -ETIMEDOUT if the seconds do not move. */
int rtc_clock_sync(int64_t *unix_s, int64_t *uptime_ms);

/* Sets the time to unix_s + ms/1000. With ms > 0, waits for the next whole
 * second before writing (the DS3231 restarts its second when the seconds
 * register is written), so the clock is right to within a few ms.
 * 0, -ENODEV, or -EINVAL outside 2000..2099. */
int rtc_clock_set(int64_t unix_s, uint32_t ms);

/* "2026-12-15 14:03:22" (UTC) into buf (at least 20 bytes). sep = ' ' or 'T'. */
void rtc_clock_format(int64_t unix_s, char sep, char *buf, size_t size);

/* "RTC DS3231     : ..." line of the "status" command. */
void rtc_clock_status(report_out_t out);

/* "time" command: without argument prints the time; with
 * "<unix>[.mmm]" or "YYYY-MM-DD hh:mm:ss" (UTC) sets it. */
void rtc_clock_command(const char *arg, report_out_t out);

#endif /* RTC_CLOCK_H */
