#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <zephyr/kernel.h>
#include <stddef.h>
#include "../sensors/sensor_profile.h"

#define PROTO_LINE_MAX 96

/*
 * Envoie une commande au capteur selon son profil :
 *   sans checksum : "cmd" + eol
 *   avec checksum : "cmd,CS," + eol   (CS = 2 caractères hex)
 * Vide d'abord les octets reçus non lus. 0 si OK, -EMSGSIZE si trop long.
 */
int protocol_send(const struct sensor_profile *p, const char *cmd);

/*
 * Attend une ligne complète (terminée par eol), vérifie le checksum et le retire.
 * line reçoit par exemple "tdo,1A2B,0FA0" (sans checksum, sans eol).
 * Retourne 0 si OK, -ETIMEDOUT si rien reçu à temps,
 * -EBADMSG si le checksum est faux (line contient alors la trame brute).
 */
int protocol_read_line(const struct sensor_profile *p, char *line, size_t size,
                       k_timeout_t timeout);

/*
 * I2C (style EZO) : écrit 'cmd', attend p->i2c_wait_ms, puis lit jusqu'à ce que
 * le circuit soit prêt (code 254 = pas prêt, on réessaie) ou que 'timeout' expire.
 * Le 1er octet lu est le code de réponse (1 = OK, 2 = erreur, 255 = pas de données) ;
 * il est retiré : line reçoit la réponse ASCII, ex. "672.0,336,0.33,1.000".
 * Retourne 0 si OK, -ETIMEDOUT, -EIO (code 2), -ENODATA (code 255) ou l'erreur du bus.
 */
int protocol_i2c_query(const struct sensor_profile *p, const char *cmd,
                       char *line, size_t size, k_timeout_t timeout);

#endif /* PROTOCOL_H */
