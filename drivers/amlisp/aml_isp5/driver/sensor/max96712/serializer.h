// SPDX-License-Identifier: GPL-2.0
#ifndef __SERIALIZER_H__
#define __SERIALIZER_H__

#include <linux/i2c.h>

enum serializer_type {
    SERIALIZER_TYPE_MAX96705 = 0,
    SERIALIZER_TYPE_MAX96717,
};

enum sensor_type {
    SENSOR_TYPE_AVM = 0,
    SENSOR_TYPE_DMS,
};

struct serializer_dev {
    int index;
    struct i2c_client *client;
    enum serializer_type type;
};

bool check_i2c_device_exists(struct i2c_adapter *adapter, u8 dev_addr);

int serializer_init(struct serializer_dev *dev, int link_idx);

#endif // __SERIALIZER_H__

