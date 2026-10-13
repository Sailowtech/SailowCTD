/*
 * Profil capteur : RINKO FT (ARO-FT), UART, trames "cmd,HEX,...,CS,<CR><LF>"
 * Pour un autre capteur : copier ce fichier, adapter les champs et les commandes,
 * puis mettre CONFIG_CTD_SENSOR="<nom_du_fichier>" dans prj.conf.
 */
#include "sensor_profile.h"
#include <zephyr/sys/util.h>

/* --- Champs ------------------------------------------------------------ */

/* T[°C] = TTTT/1000 - 5 ; 0000 => < -5 ; FFFF => > 40 */
#define TEMP_PHYS { .label = "Temp", .hex_digits = 4, .divisor = 1000, .offset = 5000, \
                    .decimals = 3, .unit = "degC", \
                    .sat_low = 0x0000, .sat_low_txt = "<= -5.000", \
                    .sat_high = 0xFFFF, .sat_high_txt = "> 40.000" }

/* DO[umol/L] = DDDD/100 ; FFFF => > 425 */
#define DO_PHYS   { .label = "DO", .hex_digits = 4, .divisor = 100, .decimals = 2, \
                    .unit = "umol/L", .sat_high = 0xFFFF, .sat_high_txt = "> 425.00" }

/* Valeurs AD brutes (affichées telles quelles) */
#define TEMP_AD   { .label = "Temp AD",  .hex_digits = 4 }
#define DO_AD     { .label = "DO AD",    .hex_digits = 4 }
#define PHASE_B   { .label = "Phase B",  .hex_digits = 4 }
#define PHASE_R   { .label = "Phase R",  .hex_digits = 4 }
#define AMP_B     { .label = "Amp B",    .hex_digits = 4 }
#define AMP_R     { .label = "Amp R",    .hex_digits = 4 }

/* LED accumulé : 8 hex, unité 10 ms => s = valeur/100 */
#define LED_TIME  { .label = "LED", .hex_digits = 8, .divisor = 100, .decimals = 2, \
                    .unit = "s" }

/* --- Réponses ---------------------------------------------------------- */

static const struct sensor_field f_do[]    = { DO_PHYS };
static const struct sensor_field f_tdo[]   = { TEMP_PHYS, DO_PHYS };
static const struct sensor_field f_tdon[]  = { TEMP_AD, DO_AD, LED_TIME };
static const struct sensor_field f_tdona[] = { TEMP_AD, DO_AD, PHASE_B, PHASE_R,
                                               AMP_B, AMP_R, LED_TIME };

/* --- Commandes --------------------------------------------------------- */

#define CMD(n, f) { .name = n, .fields = f, .n_fields = ARRAY_SIZE(f) }

static const struct sensor_cmd cmds[] = {
    CMD("do",     f_do),
    CMD("sdo",    f_do),
    CMD("tdo",    f_tdo),
    CMD("stdo",   f_tdo),
    CMD("tdon",   f_tdon),
    CMD("stdon",  f_tdon),
    CMD("tdona",  f_tdona),
    CMD("stdona", f_tdona),
};

static const struct sensor_profile profile = {
    .name = "RINKO FT",
    .eol = "\r\n",
    .checksum = CHECKSUM_SUM_COMPLEMENT,
    .reply_has_name = true,        /* réponse "tdo,HEX,HEX,CS," */
    .acq_cmd = "sdo",
    .acq_period_ms = 500,
    .acq_timeout_ms = 400,         /* < acq_period_ms */
    .cmds = cmds,
    .n_cmds = ARRAY_SIZE(cmds),
};

const struct sensor_profile *const active_sensor = &profile;
