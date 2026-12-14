#ifndef BLE_H
#define BLE_H

/* Enables BLE and starts advertising (the board becomes visible and connectable).
 * Returns 0 on success, a negative error code otherwise. */
int ble_start(void);

/* Sends a line (ending with \n, 127 characters max) to the device connected
 * over BLE, if any. Never blocks: the line is queued and sent by a BLE
 * thread; if the queue is full the line is dropped (reported later as
 * "! BLE: n line(s) lost").
 * Used by acquisition.c (live measurements...). */
void ble_print(const char *s);

#endif /* BLE_H */
