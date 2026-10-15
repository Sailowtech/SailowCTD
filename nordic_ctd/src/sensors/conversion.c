#include "conversion.h"
#include "sensor_profile.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>

#define CONV_LINE_MAX 96
#define MAX_FIELDS    16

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

/* Décimal ASCII ("-12.34") -> float, sans dépendre de strtof. 9 chiffres max. */
static bool dec_to_float(const char *s, float *out)
{
    bool neg = false;
    bool frac = false;
    int ndig = 0;
    uint32_t mant = 0;
    uint32_t div = 1;

    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }
    for (; *s; s++) {
        if (*s == '.' && !frac) {
            frac = true;
            continue;
        }
        if (*s < '0' || *s > '9' || ndig >= 9) {
            return false;
        }
        mant = mant * 10 + (uint32_t)(*s - '0');
        if (frac) {
            div *= 10;
        }
        ndig++;
    }
    if (ndig == 0) {
        return false;
    }
    float v = (float)mant / (float)div;

    *out = neg ? -v : v;
    return true;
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

/* Convertit et affiche un champ hexadécimal selon sa description */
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

int conversion_parse_response(const struct sensor_profile *p, const char *raw_line,
                              float *out, size_t max)
{
    const struct sensor_cmd *cmd = NULL;
    char line[CONV_LINE_MAX];
    char *tok[MAX_FIELDS + 1];
    char *save;
    int nt = 0;
    size_t len = strlen(raw_line);

    if (len == 0) {
        return 0;
    }

    strncpy(line, raw_line, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';

    for (char *t = strtok_r(line, ",", &save); t && nt < MAX_FIELDS + 1;
         t = strtok_r(NULL, ",", &save)) {
        tok[nt++] = t;
    }
    if (nt < 1) {
        return 0;
    }

    /*
     * reply_has_name : tok[0]=cmd, valeurs = tok[1..]
     * sinon          : valeurs = tok[0..], commande = p->acq_cmd
     */
    int first_val = p->reply_has_name ? 1 : 0;
    const char *name = p->reply_has_name ? tok[0] : p->acq_cmd;

    for (int i = 0; i < p->n_cmds; i++) {
        if (strcmp(name, p->cmds[i].name) == 0) {
            cmd = &p->cmds[i];
            break;
        }
    }
    if (cmd == NULL) {
        printk("  ! commande inconnue pour %s : %s\n", p->name, name);
        return 0;
    }
    if (cmd->n_fields > max) {
        printk("  ! tampon trop petit (%d champs)\n", cmd->n_fields);
        return 0;
    }
    if (nt - first_val != cmd->n_fields) {
        printk("  ! %d champs recus, %d attendus\n", nt - first_val, cmd->n_fields);
        return 0;
    }

    for (int i = 0; i < cmd->n_fields; i++) {
        const struct sensor_field *f = &cmd->fields[i];
        const char *s = tok[first_val + i];

        if (f->decimal) {
            float v;

            if (!dec_to_float(s, &v)) {
                printk("  ! champ %s invalide\n", f->label);
                return 0;
            }
            printk("  %s = %s %s\n", f->label, s, f->unit ? f->unit : "");
            out[i] = v;
            continue;
        }

        uint32_t raw;

        if (strlen(s) != f->hex_digits || !hex_to_u32(s, f->hex_digits, &raw)) {
            printk("  ! champ %s invalide\n", f->label);
            return 0;
        }
        print_field(f, raw);
        out[i] = (float)((int64_t)raw - f->offset) / (float)(f->divisor ? f->divisor : 1);
    }
    return cmd->n_fields;
}
