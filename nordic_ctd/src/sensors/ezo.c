/*
 * Profil capteur : Atlas Scientific EZO-EC (conductivité), I2C (adresse 100), ASCII.
 * En I2C, pas de "*OK" ni de "\r" : la réponse est précédée d'un octet de statut.
 * Pour revenir en UART : .bus = SENSOR_BUS_UART (et envoyer "Baud,9600" en I2C).
 * Trames : "cmd\r" -> "v1,v2,v3,v4\r" puis "*OK\r" (si RESPONSE,1, par défaut).
 * Pas de checksum. Valeurs en décimal ASCII (pas d'hexadécimal), et la réponse
 * ne répète PAS le nom de la commande (contrairement au RINKO).
 *
 * Pour l'utiliser : mettre CONFIG_CTD_SENSOR="ezo" dans prj.conf.
 * Réglage préalable de la sonde : K,10 (sonde K10), C,0 (arrêt du mode continu).
 */
#include "sensor_profile.h"
#include <zephyr/sys/util.h>

/* --- Champs ------------------------------------------------------------ */
/* .decimal = true : champ lu comme nombre décimal ASCII et affiché tel quel */

/* Conductivité */
#define EC_F   { .label = "EC",  .decimal = true, .unit = "uS/cm" }

/* Solides dissous totaux */
#define TDS_F  { .label = "TDS", .decimal = true, .unit = "ppm" }

/* Salinité (échelle pratique) */
#define SAL_F  { .label = "Sal", .decimal = true, .unit = "PSU" }

/* Densité de l'eau de mer (SG) */
#define SG_F   { .label = "SG",  .decimal = true }

/* --- Réponses ---------------------------------------------------------- */

/*
 * Sortie par défaut : EC,TDS,S,SG.
 * Si tu désactives des sorties (O,TDS,0 / O,SG,0), adapte cette liste
 * (ex. { EC_F, SAL_F }), sinon le nombre de champs ne correspond plus.
 */
static const struct sensor_field f_r[] = { EC_F, TDS_F, SAL_F, SG_F };

/* --- Commandes --------------------------------------------------------- */

#define CMD(n, f) { .name = n, .fields = f, .n_fields = ARRAY_SIZE(f) }

/*
 * Commandes qui renvoient des mesures :
 *   R          lecture (~600 ms)
 *   RT,<t>     lecture compensée en température (t en degC)
 * Autres commandes utiles (réponse = "*OK" ou "?xxx,..." : à envoyer avec "tx") :
 *   K,<k> / K,?       constante de la sonde (0.1, 1, 10)
 *   T,<t> / T,?       température de compensation
 *   O,<EC|TDS|S|SG>,<0|1> / O,?   paramètres de sortie
 *   Cal,dry | Cal,low,<n> | Cal,high,<n> | Cal,clear | Cal,?
 *   C,<0|1|n> / C,?   mode continu
 *   RESPONSE,<0|1>    activer/désactiver le "*OK"
 *   I  (info)   Status   Sleep   Factory   Baud,<n>   I2C,<adr>
 */
static const struct sensor_cmd cmds[] = {
    CMD("R",  f_r),
    CMD("RT", f_r),
};

const struct sensor_profile ezo_ec_profile = {
    .name = "EZO-EC",
    .bus = SENSOR_BUS_I2C,
    .i2c_addr = 100,               /* défaut EC ; change avec la commande I2C,<adr> */
    .i2c_wait_ms = 600,            /* temps de conversion de R */
    .eol = "\r",
    .checksum = CHECKSUM_NONE,
    .reply_has_name = false,       /* la réponse ne contient pas le nom de la commande */
    .acq_cmd = "R",
    .acq_period_ms = 1000,         /* conversion ~600 ms : 1 Hz max */
    .acq_timeout_ms = 900,         /* < acq_period_ms */
    .cmds = cmds,
    .n_cmds = ARRAY_SIZE(cmds),
};

