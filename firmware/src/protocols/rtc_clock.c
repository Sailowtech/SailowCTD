/*
 * DS3231 real-time clock: read, set, and link to the board's uptime.
 *
 * Registers 0x00..0x06 hold the time in BCD (seconds, minutes, hours,
 * day of week, date, month, year 00..99 = 2000..2099). The OSF bit of the
 * status register is 1 when the oscillator has stopped (first power-up, or
 * power lost without a coin cell): the time is then not trusted until it is
 * set again. The I2C bus is shared with the EZO sensors: the bus driver
 * serialises the transfers, so this needs no lock against them.
 */
#include "rtc_clock.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>

#define DS3231_ADDR         0x68
#define DS3231_REG_TIME     0x00    /* 7 registers: s, min, h, dow, date, month, year */
#define DS3231_REG_CONTROL  0x0E
#define DS3231_REG_STATUS   0x0F
#define DS3231_EOSC         BIT(7)  /* control: 1 = oscillator stopped on battery */
#define DS3231_OSF          BIT(7)  /* status: 1 = oscillator has stopped, time lost */
#define DS3231_12H          BIT(6)  /* hours register: 12-hour mode */
#define DS3231_PM           BIT(5)

#define UNIX_2000           946684800LL     /* 2000-01-01 00:00:00 UTC */
#define UNIX_2100           4102444800LL    /* 2100-01-01 00:00:00 UTC */

#define SYNC_POLL_MS        2               /* seconds tick detection step */
#define SYNC_MAX_MS         1100

static const struct device *const i2c = DEVICE_DT_GET(DT_ALIAS(sensor_i2c));
static K_MUTEX_DEFINE(rtc_lock);    /* several threads: console, BLE, acquisition */

/* ------------------------------------------------------------------ */
/* Dates (proleptic Gregorian calendar, H. Hinnant's algorithms)       */
/* ------------------------------------------------------------------ */

static int64_t days_from_civil(int y, int m, int d)
{
	y -= (m <= 2);
	const int era = (y >= 0 ? y : y - 399) / 400;
	const int yoe = y - era * 400;
	const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return (int64_t)era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
	z += 719468;
	const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	const int doe = (int)(z - era * 146097);
	const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const int mp = (5 * doy + 2) / 153;

	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
	*y = (int)(yoe + era * 400) + (*m <= 2);
}

static int64_t to_unix(int y, int mo, int d, int h, int mi, int s)
{
	return days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
}

void rtc_clock_format(int64_t unix_s, char sep, char *buf, size_t size)
{
	int64_t days = unix_s / 86400;
	int sec = (int)(unix_s % 86400);
	int y, mo, d;

	if (sec < 0) {
		sec += 86400;
		days--;
	}
	civil_from_days(days, &y, &mo, &d);
	snprintk(buf, size, "%04d-%02d-%02d%c%02d:%02d:%02d", y, mo, d, sep,
		 sec / 3600, (sec / 60) % 60, sec % 60);
}

/* ------------------------------------------------------------------ */
/* DS3231 registers                                                    */
/* ------------------------------------------------------------------ */

/* bcd2bin() / bin2bcd(): zephyr/sys/util.h */
static int64_t regs_to_unix(const uint8_t r[7])
{
	int h;

	if (r[2] & DS3231_12H) {
		h = bcd2bin(r[2] & 0x1F) % 12 + ((r[2] & DS3231_PM) ? 12 : 0);
	} else {
		h = bcd2bin(r[2] & 0x3F);
	}
	return to_unix(2000 + bcd2bin(r[6]), bcd2bin(r[5] & 0x1F), bcd2bin(r[4] & 0x3F),
		       h, bcd2bin(r[1] & 0x7F), bcd2bin(r[0] & 0x7F));
}

/* 0 = time valid, -ENODEV = no answer, -ENODATA = time not set (OSF) */
static int check_valid(void)
{
	uint8_t st;

	if (!device_is_ready(i2c) || i2c_reg_read_byte(i2c, DS3231_ADDR, DS3231_REG_STATUS, &st)) {
		return -ENODEV;
	}
	return (st & DS3231_OSF) ? -ENODATA : 0;
}

static int read_time(int64_t *unix_s)
{
	uint8_t r[7];

	if (i2c_burst_read(i2c, DS3231_ADDR, DS3231_REG_TIME, r, sizeof(r))) {
		return -ENODEV;
	}
	*unix_s = regs_to_unix(r);
	return 0;
}

int rtc_clock_get(int64_t *unix_s)
{
	k_mutex_lock(&rtc_lock, K_FOREVER);
	int rc = check_valid();

	if (rc == 0) {
		rc = read_time(unix_s);
	}
	k_mutex_unlock(&rtc_lock);
	return rc;
}

int rtc_clock_sync(int64_t *unix_s, int64_t *uptime_ms)
{
	uint8_t s0, s;
	int rc;

	k_mutex_lock(&rtc_lock, K_FOREVER);
	rc = check_valid();
	if (rc == 0 && i2c_reg_read_byte(i2c, DS3231_ADDR, DS3231_REG_TIME, &s0)) {
		rc = -ENODEV;
	}
	if (rc == 0) {
		int64_t end = k_uptime_get() + SYNC_MAX_MS;

		rc = -ETIMEDOUT;
		while (k_uptime_get() < end) {
			k_msleep(SYNC_POLL_MS);
			if (i2c_reg_read_byte(i2c, DS3231_ADDR, DS3231_REG_TIME, &s)) {
				rc = -ENODEV;
				break;
			}
			if (s != s0) {
				/* the second has just started: uptime now = that second */
				*uptime_ms = k_uptime_get();
				rc = read_time(unix_s);
				break;
			}
		}
	}
	k_mutex_unlock(&rtc_lock);
	return rc;
}

int rtc_clock_set(int64_t unix_s, uint32_t ms)
{
	uint8_t r[8];
	uint8_t v;
	int y, mo, d;
	int rc = 0;

	if (ms >= 1000) {
		return -EINVAL;
	}
	if (ms > 0) {
		unix_s++;       /* written at the next whole second */
	}
	if (unix_s < UNIX_2000 || unix_s >= UNIX_2100) {
		return -EINVAL;
	}

	k_mutex_lock(&rtc_lock, K_FOREVER);
	if (!device_is_ready(i2c)) {
		rc = -ENODEV;
		goto out;
	}
	if (ms > 0) {
		k_msleep(1000 - ms);
	}

	int64_t days = unix_s / 86400;
	int sec = (int)(unix_s % 86400);

	civil_from_days(days, &y, &mo, &d);
	r[0] = DS3231_REG_TIME;
	r[1] = bin2bcd((uint8_t)(sec % 60));
	r[2] = bin2bcd((uint8_t)((sec / 60) % 60));
	r[3] = bin2bcd((uint8_t)(sec / 3600));      /* 24-hour mode */
	r[4] = (uint8_t)((days + 3) % 7 + 1);       /* 1 = Monday (1970-01-01 was a Thursday) */
	r[5] = bin2bcd((uint8_t)d);
	r[6] = bin2bcd((uint8_t)mo);
	r[7] = bin2bcd((uint8_t)(y - 2000));
	if (i2c_write(i2c, r, sizeof(r), DS3231_ADDR)) {
		rc = -ENODEV;
		goto out;
	}
	/* oscillator kept running on the coin cell, and time marked valid */
	if (i2c_reg_read_byte(i2c, DS3231_ADDR, DS3231_REG_CONTROL, &v) == 0 && (v & DS3231_EOSC)) {
		i2c_reg_write_byte(i2c, DS3231_ADDR, DS3231_REG_CONTROL, v & ~DS3231_EOSC);
	}
	if (i2c_reg_read_byte(i2c, DS3231_ADDR, DS3231_REG_STATUS, &v) ||
	    i2c_reg_write_byte(i2c, DS3231_ADDR, DS3231_REG_STATUS, v & ~DS3231_OSF)) {
		rc = -ENODEV;
	}
out:
	k_mutex_unlock(&rtc_lock);
	return rc;
}

/* ------------------------------------------------------------------ */
/* Commands                                                            */
/* ------------------------------------------------------------------ */

void rtc_clock_status(report_out_t out)
{
	int64_t now;
	char buf[24];
	int rc = rtc_clock_get(&now);

	out("RTC DS3231     : ");
	if (rc == 0) {
		rtc_clock_format(now, ' ', buf, sizeof(buf));
		out("OK, %s UTC\n", buf);
	} else if (rc == -ENODATA) {
		/* stays so until the time is set, even with a coin cell */
		out("OK, time not set (never set, or lost without a coin cell)\n");
	} else {
		out("ABSENT (no reply at address 0x%02x)\n", DS3231_ADDR);
	}
}

/* Reads n digits; NULL if they are not there */
static const char *digits(const char *p, int n, int *v)
{
	*v = 0;
	for (int i = 0; i < n; i++, p++) {
		if (*p < '0' || *p > '9') {
			return NULL;
		}
		*v = *v * 10 + (*p - '0');
	}
	return p;
}

/* "YYYY-MM-DD hh:mm:ss" or "YYYY-MM-DDThh:mm:ss[Z]" */
static int parse_date(const char *p, int64_t *unix_s)
{
	int y, mo, d, h, mi, s;

	if (!(p = digits(p, 4, &y)) || *p++ != '-' || !(p = digits(p, 2, &mo)) || *p++ != '-' ||
	    !(p = digits(p, 2, &d)) || (*p != ' ' && *p != 'T') || !(p = digits(p + 1, 2, &h)) ||
	    *p++ != ':' || !(p = digits(p, 2, &mi)) || *p++ != ':' || !(p = digits(p, 2, &s))) {
		return -EINVAL;
	}
	if (*p == 'Z') {
		p++;
	}
	if (*p != '\0' || mo < 1 || mo > 12 || d < 1 || h > 23 || mi > 59 || s > 59 ||
	    d > (int)(days_from_civil(mo == 12 ? y + 1 : y, mo == 12 ? 1 : mo + 1, 1) -
		      days_from_civil(y, mo, 1))) {
		return -EINVAL;
	}
	*unix_s = to_unix(y, mo, d, h, mi, s);
	return 0;
}

void rtc_clock_command(const char *arg, report_out_t out)
{
	int64_t t;
	uint32_t ms = 0;
	char buf[24];
	int rc;

	while (*arg == ' ') {
		arg++;
	}
	if (*arg == '\0') {
		rc = rtc_clock_get(&t);
		if (rc == 0) {
			rtc_clock_format(t, ' ', buf, sizeof(buf));
			out("Time: %s UTC\n", buf);
		} else if (rc == -ENODATA) {
			out("Time: not set (time YYYY-MM-DD hh:mm:ss, in UTC)\n");
		} else {
			out("! time: clock not answering (DS3231 module, I2C link)\n");
		}
		return;
	}

	if (strchr(arg, '-')) {
		rc = parse_date(arg, &t);
	} else {
		/* "<unix>" or "<unix>.<ms>" (sent by ctd_interface.html) */
		char *e;

		t = strtoll(arg, &e, 10);
		rc = (e == arg) ? -EINVAL : 0;
		if (rc == 0 && *e == '.') {
			const char *f = e + 1;
			uint32_t scale = 100;

			for (; *f >= '0' && *f <= '9'; f++) {
				ms += (uint32_t)(*f - '0') * scale;
				scale /= 10;
			}
			e = (char *)f;
		}
		if (*e != '\0') {
			rc = -EINVAL;
		}
	}
	if (rc) {
		out("usage: time [YYYY-MM-DD hh:mm:ss | unix_seconds], in UTC\n");
		return;
	}

	rc = rtc_clock_set(t, ms);
	if (rc == -EINVAL) {
		out("! time: out of range (years 2000 to 2099)\n");
	} else if (rc) {
		out("! time: clock not answering (DS3231 module, I2C link)\n");
	} else if (rtc_clock_get(&t) == 0) {
		rtc_clock_format(t, ' ', buf, sizeof(buf));
		out("Time set: %s UTC\n", buf);
	} else {
		out("! time: written, but the clock does not keep it\n");
	}
}
