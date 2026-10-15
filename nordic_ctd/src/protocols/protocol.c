#include "protocol.h"
#include "checksum.h"
#include "ctd_uart.h"
#include "i2c.h"

#include <stdio.h>
#include <string.h>

static const char hexdig[] = "0123456789ABCDEF";

/* Construit la trame à envoyer. Retourne sa longueur, 0 si trop longue. */
static size_t build_request(const struct sensor_profile *p, const char *cmd,
                            char *out, size_t size)
{
    size_t n = strlen(cmd);
    size_t eol_len = strlen(p->eol);
    bool cs = (p->checksum != CHECKSUM_NONE);

    if (n + (cs ? 4 : 0) + eol_len + 1 > size) {
        return 0;
    }
    memcpy(out, cmd, n);
    if (cs) {
        out[n++] = ',';
        uint8_t v = checksum_compute(p->checksum, out, n);   /* couvre "cmd," */
        out[n++] = hexdig[v >> 4];
        out[n++] = hexdig[v & 0x0F];
        out[n++] = ',';
    }
    memcpy(out + n, p->eol, eol_len);
    return n + eol_len;
}

int protocol_send(const struct sensor_profile *p, const char *cmd)
{
    char frame[PROTO_LINE_MAX];
    size_t n = build_request(p, cmd, frame, sizeof(frame));

    if (n == 0) {
        return -EMSGSIZE;
    }
    ctd_uart_flush_rx();
    ctd_uart_write((const uint8_t *)frame, n);
    return 0;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Vérifie "....,CS," et retire ",CS," de la ligne. */
static int check_and_strip(const struct sensor_profile *p, char *line, size_t len)
{
    if (p->checksum == CHECKSUM_NONE) {
        return 0;
    }
    if (len < 4 || line[len - 1] != ',' || line[len - 4] != ',') {
        return -EBADMSG;
    }
    int hi = hex_digit(line[len - 3]);
    int lo = hex_digit(line[len - 2]);

    if (hi < 0 || lo < 0) {
        return -EBADMSG;
    }
    /* le checksum couvre tout jusqu'à la virgule avant CS incluse */
    if (checksum_compute(p->checksum, line, len - 3) != (uint8_t)((hi << 4) | lo)) {
        return -EBADMSG;
    }
    line[len - 4] = '\0';
    return 0;
}

int protocol_read_line(const struct sensor_profile *p, char *line, size_t size,
                       k_timeout_t timeout)
{
    size_t eol_len = strlen(p->eol);
    char end_ch = (eol_len > 0) ? p->eol[eol_len - 1] : '\n';
    k_timepoint_t end = sys_timepoint_calc(timeout);
    size_t len = 0;

    while (1) {
        uint8_t b;

        if (ctd_uart_read(&b, 1, sys_timepoint_timeout(end)) == 0) {
            return -ETIMEDOUT;
        }
        if (b == (uint8_t)end_ch) {
            if (len == 0) {
                continue;            /* ligne vide : on ignore */
            }
            break;
        }
        if (b == '\r' || b == '\n') {
            continue;
        }
        if (len < size - 1) {
            line[len++] = (char)b;
        }
    }
    line[len] = '\0';
    return check_and_strip(p, line, len);
}

/* ------------------------------------------------------------------ */
/* I2C (EZO) : commande ASCII, délai, puis lecture "code + texte + 0"  */
/* ------------------------------------------------------------------ */

#define I2C_REPLY_MAX 64
#define I2C_POLL_MS   50

int protocol_i2c_query(const struct sensor_profile *p, const char *cmd,
                       char *line, size_t size, k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);
    uint8_t buf[I2C_REPLY_MAX];
    int ret = ctd_i2c_write(p->i2c_addr, (const uint8_t *)cmd, strlen(cmd));

    if (ret) {
        return ret;
    }
    k_msleep(p->i2c_wait_ms);

    while (1) {
        ret = ctd_i2c_read(p->i2c_addr, buf, sizeof(buf));
        if (ret) {
            return ret;
        }
        switch (buf[0]) {
        case 1: {                         /* succès */
            size_t n = 0;

            while (n + 1 < sizeof(buf) && n < size - 1 && buf[1 + n] != 0) {
                line[n] = (char)buf[1 + n];
                n++;
            }
            line[n] = '\0';
            return 0;
        }
        case 254:                         /* mesure pas encore prête */
            break;
        case 255:
            return -ENODATA;
        default:                          /* 2 = erreur de syntaxe */
            return -EIO;
        }
        if (sys_timepoint_expired(end)) {
            return -ETIMEDOUT;
        }
        k_msleep(I2C_POLL_MS);
    }
}
