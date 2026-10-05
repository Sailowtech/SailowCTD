#include "checksum.h"

uint8_t checksum_compute(enum checksum_type type, const char *data, size_t len)
{
    uint32_t acc = 0;

    switch (type) {
    case CHECKSUM_SUM_COMPLEMENT:
        for (size_t i = 0; i < len; i++) {
            acc += (uint8_t)data[i];
        }
        return (uint8_t)(~acc & 0xFF);

    case CHECKSUM_XOR:
        for (size_t i = 0; i < len; i++) {
            acc ^= (uint8_t)data[i];
        }
        return (uint8_t)acc;

    case CHECKSUM_NONE:
    default:
        return 0;
    }
}
