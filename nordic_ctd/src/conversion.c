#include "conversion.h"
#include "sensors/sensor_profile.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <stdbool.h>

#define CONV_LINE_MAX 96
#define MAX_FIELDS    16

/* Checksum : somme des octets, complément à 1, octet de poids faible */
static uint8_t checksum(const char *s, size_t len)
{
    uint32_t sum = 0;

    for (size_t i = 0; i < len; i++) {
        sum += (uint8_t)s[i];
    }
    return (uint8_t)(~sum & 0xFF);
}

/* Hex -> entier. Retourne false si caractère invalide */
static bool hex_to_u32(const char *s, size_t len, uint32_t *out)
{
    uint32_t v = 0;

    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        uint8_t d;

        if (c >= '0' && c <= '9')      d = c - '0';
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else return false;
        v = (v << 4) | d;
    }
    *out = v;
    return true;
}

/* Vérifie le checksum d'une réponse "cmd,HEX,...,CS," */
static bool check_rx_checksum(const char *line, size_t len)
{
    uint32_t cs;

    if (len < 4 || line[len - 1] != ',' || line[len - 4] != ',') {
        return false;
    }
    if (!hex_to_u32(line + len - 3, 2, &cs)) {
        return false;
    }
    return checksum(line, len - 3) == (uint8_t)cs;
}

/* Écrit val/div avec 'dec' décimales dans out (sans float) */
static void fmt_fixed(char *out, size_t sz, int64_t val, uint32_t div, uint8_t dec)
{
    bool neg = val < 0;
    uint32_t mag = (uint32_t)(neg ? -val : val);
    unsigned int ip = mag / div;
    uint32_t fp = mag % div;
    char frac[10];

    if (dec == 0) {
        snprintk(out, sz, "%s%u", neg ? "-" : "", ip);
        return;
    }
    if (dec > 9) {
        dec = 9;
    }
    for (int i = dec - 1; i >= 0; i--) {
        frac[i] = '0' + (fp % 10);
        fp /= 10;
    }
    frac[dec] = '\0';
    snprintk(out, sz, "%s%u.%s", neg ? "-" : "", ip, frac);
}

/* Convertit et affiche un champ selon sa description */
static void print_field(const struct sensor_field *f, uint32_t raw)
{
    char val[24];
    uint32_t div = f->divisor ? f->divisor : 1;
    const char *unit = f->unit ? f->unit : "";

    if (f->sat_low_txt && raw == f->sat_low) {
        printk("  %s = %s %s (sature bas)\n", f->label, f->sat_low_txt, unit);
        return;
    }
    if (f->sat_high_txt && raw == f->sat_high) {
        printk("  %s = %s %s (sature haut)\n", f->label, f->sat_high_txt, unit);
        return;
    }
    fmt_fixed(val, sizeof(val), (int64_t)raw - f->offset, div, f->decimals);
    printk("  %s = %s %s\n", f->label, val, unit);
}

void conversion_parse_response(const char *raw_line)
{
    const struct sensor_profile *p = active_sensor;
    const struct sensor_cmd *cmd = NULL;
    char line[CONV_LINE_MAX];
    char *tok[MAX_FIELDS + 2];
    char *save;
    int nt = 0;
    size_t len = strlen(raw_line);

    if (len == 0) {
        return;
    }
    if (!check_rx_checksum(raw_line, len)) {
        printk("  ! checksum invalide ou trame incomplete\n");
        return;
    }

    strncpy(line, raw_line, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';

    for (char *t = strtok_r(line, ",", &save); t && nt < MAX_FIELDS + 2;
         t = strtok_r(NULL, ",", &save)) {
        tok[nt++] = t;
    }
    if (nt < 3) {
        return;
    }

    /* tok[0]=cmd, tok[1..nt-2]=valeurs, tok[nt-1]=checksum */
    for (int i = 0; i < p->n_cmds; i++) {
        if (strcmp(tok[0], p->cmds[i].name) == 0) {
            cmd = &p->cmds[i];
            break;
        }
    }
    if (cmd == NULL) {
        printk("  ! commande inconnue pour %s : %s\n", p->name, tok[0]);
        return;
    }
    if (nt - 2 != cmd->n_fields) {
        printk("  ! %d champs recus, %d attendus\n", nt - 2, cmd->n_fields);
        return;
    }

    for (int i = 0; i < cmd->n_fields; i++) {
        const struct sensor_field *f = &cmd->fields[i];
        const char *s = tok[1 + i];
        uint32_t raw;

        if (strlen(s) != f->hex_digits || !hex_to_u32(s, f->hex_digits, &raw)) {
            printk("  ! champ %s invalide\n", f->label);
            return;
        }
        print_field(f, raw);
    }
}
