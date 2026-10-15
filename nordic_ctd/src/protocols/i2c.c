#include "i2c.h"

#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <errno.h>

static const struct device *ctd_i2c = DEVICE_DT_GET(DT_ALIAS(sensor_i2c));

int ctd_i2c_init(void)
{
    if (!device_is_ready(ctd_i2c)) {
        return -ENODEV;
    }
    return 0;
}

int ctd_i2c_write(uint16_t addr, const uint8_t *data, size_t len)
{
    return i2c_write(ctd_i2c, data, len, addr);
}

int ctd_i2c_read(uint16_t addr, uint8_t *buf, size_t len)
{
    return i2c_read(ctd_i2c, buf, len, addr);
}
