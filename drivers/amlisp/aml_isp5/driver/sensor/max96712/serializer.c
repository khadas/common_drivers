// SPDX-License-Identifier: GPL-2.0
#include "serializer.h"

#include "../i2c_api.h"
#include "max96705.h"
#include "max96717.h"

bool check_i2c_device_exists(struct i2c_adapter *adapter, u8 dev_addr)
{
    struct i2c_client *client = NULL;
    bool dev_exists = false;
    int ret;

    client = i2c_new_dummy_device(adapter, dev_addr);
    if (IS_ERR(client)) {
        pr_err("Failed to create dummy client for addr 0x%02x\n", dev_addr);
        return false;
    }

    ret = i2c_smbus_read_byte(client);
    if (ret >= 0) {
        dev_exists = true;
        pr_info("I2C device 0x%02x found\n", dev_addr);
    } else {
        pr_warn("I2C device 0x%02x not found (ret=%d)\n", dev_addr, ret);
    }

    i2c_unregister_device(client);

    return dev_exists;
}

int serializer_init(struct serializer_dev *dev, int link_idx)
{
    if (dev->type == SERIALIZER_TYPE_MAX96705) {
        return max96705_init(dev, link_idx);
    } else if (dev->type == SERIALIZER_TYPE_MAX96717) {
        return max96717_init(dev, link_idx);
    }
    dev_err(&dev->client->dev, "Unknown serializer type %d\n", dev->type);
    return -1;
}
