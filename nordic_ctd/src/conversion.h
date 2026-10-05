#ifndef CONVERSION_H
#define CONVERSION_H

/*
 * Analyse une réponse complète du capteur (sans CR/LF), ex. "tdo,1A2B,0FA0,5C,"
 * Vérifie le checksum, retrouve la commande dans le profil actif (active_sensor),
 * convertit chaque champ et affiche le résultat.
 */
void conversion_parse_response(const char *line);

#endif /* CONVERSION_H */
