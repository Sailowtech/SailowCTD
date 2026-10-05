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

#endif /* PROTOCOL_H */
