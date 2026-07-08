// SPDX-License-Identifier: GPL-2.0

#include <linux/version.h>

#include "../i2c_api.h"
#include "max96705.h"

#define MAX96705_ID 0b01000001 // from reg 0x1e

#define DEFAULT_MAX96705_I2C_ADDR 0X40

int max96705_read_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 *value)
{
    return i2c_read_a8d8(client, slave_addr, reg_addr, value);
}

int max96705_write_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 value)
{
    return i2c_write_a8d8(client, slave_addr, reg_addr, value);
}

int max96705_get_id(struct i2c_client *client, u8 slave_addr)
{
    u8 val = 0;
    max96705_read_reg(client, slave_addr, 0x1e, &val);
    return val;
}

u8 max96705_get_default_slave_addr(void)
{
    return DEFAULT_MAX96705_I2C_ADDR;
}

// 7 bits slave addr.
// idx 0/1/2/3
u8 max96705_get_slave_addr_by_idx(int idx)
{
    u8 val = 0;
    val = DEFAULT_MAX96705_I2C_ADDR + idx + 1;
    return val;
}

bool max96705_detect(struct i2c_client *client, u8 slave_addr)
{
    u8 id = max96705_get_id(client, slave_addr);
    return id == MAX96705_ID;
}

int max96705_init(struct serializer_dev *dev, int link_idx)
{
    u8 slave_addr = max96705_get_default_slave_addr();
    // do not change 96705 i2c addr
    max96705_write_reg(dev->client, slave_addr, 0x07, 0x84);
    msleep(5);
    max96705_write_reg(dev->client, slave_addr, 0x06, 0xa4);
    return 0;
}
