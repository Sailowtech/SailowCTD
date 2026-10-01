#include "conversion.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <string.h>

#define CONV_LINE_MAX 96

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

void conv_temp_phys(uint32_t raw)
{
    if (raw == 0x0000) {
        printk("  Temp = <= -5.000 degC (sature bas)\n");
    } else if (raw == 0xFFFF) {
        printk("  Temp = > 40.000 degC (sature haut)\n");
    } else {
        int32_t milli = (int32_t)raw - 5000;   /* millièmes de °C */
        uint32_t a = (milli < 0) ? (uint32_t)(-milli) : (uint32_t)milli;

        printk("  Temp = %s%u.%03u degC\n", (milli < 0) ? "-" : "",
               (unsigned int)(a / 1000), (unsigned int)(a % 1000));
    }
}

void conv_do_phys(uint32_t raw)
{
    if (raw == 0xFFFF) {
        printk("  DO   = > 425.00 umol/L (sature)\n");
    } else {
        printk("  DO   = %u.%02u umol/L\n",
               (unsigned int)(raw / 100), (unsigned int)(raw % 100));
    }
}

void conv_led_time(uint32_t raw)
{
    printk("  LED  = %u.%02u s\n",
           (unsigned int)(raw / 100), (unsigned int)(raw % 100));
}

/*
 * Vérifie le checksum d'une réponse "cmd,HEX,...,CS,"
 * Le checksum couvre tout jusqu'à la virgule précédant CS incluse.
 */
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

void conversion_parse_response(const char *raw_line)
{
    char line[CONV_LINE_MAX];
    char *tok[12];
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

    for (char *t = strtok_r(line, ",", &save); t && nt < 12;
         t = strtok_r(NULL, ",", &save)) {
        tok[nt++] = t;
    }
    if (nt < 3) {
        return;
    }

    /* tok[0]=cmd, tok[1..nt-2]=valeurs, tok[nt-1]=checksum */
    const char *cmd = tok[0];
    int nv = nt - 2;
    uint32_t v[7];

    if (nv > 7) {
        return;
    }
    for (int i = 0; i < nv; i++) {
        size_t flen = strlen(tok[1 + i]);
        /* le champ LED (dernier de tdon / tdona) fait 8 caractères, les autres 4 */
        size_t exp = ((nv == 3 && i == 2) || (nv == 7 && i == 6)) ? 8 : 4;

        if (flen != exp || !hex_to_u32(tok[1 + i], flen, &v[i])) {
            printk("  ! champ %d invalide\n", i);
            return;
        }
    }

    if ((!strcmp(cmd, "do") || !strcmp(cmd, "sdo")) && nv == 1) {
        conv_do_phys(v[0]);
    } else if ((!strcmp(cmd, "tdo") || !strcmp(cmd, "stdo")) && nv == 2) {
        conv_temp_phys(v[0]);
        conv_do_phys(v[1]);
    } else if ((!strcmp(cmd, "tdon") || !strcmp(cmd, "stdon")) && nv == 3) {
        printk("  Temp AD = %u, DO AD = %u\n",
               (unsigned int)v[0], (unsigned int)v[1]);
        conv_led_time(v[2]);
    } else if ((!strcmp(cmd, "tdona") || !strcmp(cmd, "stdona")) && nv == 7) {
        printk("  Temp AD = %u, DO AD = %u\n",
               (unsigned int)v[0], (unsigned int)v[1]);
        printk("  Phase B = %u, Phase R = %u\n",
               (unsigned int)v[2], (unsigned int)v[3]);
        printk("  Amp B = %u, Amp R = %u\n",
               (unsigned int)v[4], (unsigned int)v[5]);
        conv_led_time(v[6]);
    }
}