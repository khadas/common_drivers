// SPDX-License-Identifier: GPL-2.0

#include <linux/version.h>

#include "serializer.h"
#include "../i2c_api.h"
#include "max96717.h"

#define MAX96717_ID 0xC8// from reg 0x0D, dev id (datasheet 0xBF, tested, 0xC8)

#define DEFAULT_MAX96717_I2C_ADDR 0x40

int max96717_read_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 *value)
{
    return i2c_read_a16d8(client, slave_addr, reg_addr, value);
}

int max96717_write_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 value)
{
    return i2c_write_a16d8(client, slave_addr, reg_addr, value);
}

int max96717_get_id(struct i2c_client *client, u8 slave_addr)
{
    u8 val = 0;
    max96717_read_reg(client, slave_addr, 0x0D, &val);
    return val;
}

// 7 bits slave addr.
// idx 0/1/2/3
u8 max96717_get_slave_addr_by_idx(int idx)
{
    u8 val = 0;
    val = DEFAULT_MAX96717_I2C_ADDR + idx + 1;
    return val;
}

bool max96717_detect(struct i2c_client *client, u8 slave_addr)
{
    u8 id = max96717_get_id(client, slave_addr);
    return id == MAX96717_ID;
}

int max96717_init(struct serializer_dev *dev, int link_idx)
{
    bool found = false;
    u8 warm_boot_addr = max96717_get_slave_addr_by_idx(link_idx);
    u8 cold_boot_addr = DEFAULT_MAX96717_I2C_ADDR;
    u8 working_addr = warm_boot_addr;

    for (int i = 0; i < 10; i++)
    {
        if (check_i2c_device_exists(dev->client->adapter, cold_boot_addr))
        {
            working_addr = cold_boot_addr;
            found = true;
            break;
        }
        if (check_i2c_device_exists(dev->client->adapter, warm_boot_addr))
        {
            working_addr = warm_boot_addr;
            found = true;
            break;
        }
        usleep_range(10 * 1000, 20 * 1000);
        dev_warn(&dev->client->dev, "max96717 not found, try %d times", i);
    }
    if (found)
    {
        dev_info(&dev->client->dev, "max96717 found, i2c addr 0x%02x", working_addr);
        max96717_write_reg(dev->client, working_addr, 0x0318, 0x5e);
        max96717_write_reg(dev->client, working_addr, 0x02d6, 0x84);
        max96717_write_reg(dev->client, working_addr, 0x02d8, 0xa8);
        if (working_addr != warm_boot_addr)
            max96717_write_reg(dev->client, working_addr, 0x0000, warm_boot_addr << 1);
    }
    else
    {
        dev_err(&dev->client->dev, "max96717 not found");
    }
    return 0;
}
