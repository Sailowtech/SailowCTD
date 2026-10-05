#ifndef BLE_H
#define BLE_H

/* Active le BLE et lance l'annonce (la carte devient visible et connectable).
 * Retourne 0 si OK, un code d'erreur négatif sinon. */
int ble_start(void);

#endif /* BLE_H */