#ifndef BLE_H
#define BLE_H

/* Active le BLE et lance l'annonce (la carte devient visible et connectable).
 * Retourne 0 si OK, un code d'erreur négatif sinon. */
int ble_start(void);

/* Envoie une ligne (terminée par \n, 127 caractères max) à l'appareil
 * connecté en BLE, s'il y en a un. N'attend jamais : la ligne est mise en
 * file et envoyée par un thread du BLE ; si la file est pleine elle est
 * perdue (signalé ensuite par "! BLE: n ligne(s) perdue(s)").
 * Utilisé par acquisition.c (mesures en direct...). */
void ble_print(const char *s);

#endif /* BLE_H */
