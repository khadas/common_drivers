// SPDX-License-Identifier: GPL-2.0

#include <linux/delay.h>
#include "max96712.h"
#include "max96712_gmsl.h"

int max96712_gmsl_1_set_him_mode(struct max96712_dev *dev, int enable)
{
    if (1 == enable)
    {
        // Turn on HIM on MAX96712
        // 0x0b06 , default 0xef. him is enabled.
        max96712_update_bits(dev, 0x0B06, 0x80, 0x80); // Link A HIM
        max96712_update_bits(dev, 0x0C06, 0x80, 0x80); // Link B HIM
        max96712_update_bits(dev, 0x0D06, 0x80, 0x80); // Link C HIM
        max96712_update_bits(dev, 0x0E06, 0x80, 0x80); // Link D HIM
    }
    else
    {
        max96712_update_bits(dev, 0x0B06, 0x80, 0x00); // Link A HIM
        max96712_update_bits(dev, 0x0C06, 0x80, 0x00); // Link B HIM
        max96712_update_bits(dev, 0x0D06, 0x80, 0x00); // Link C HIM
        max96712_update_bits(dev, 0x0E06, 0x80, 0x00); // Link D HIM
    }
    return 0;
}

int max96712_gmsl_1_set_hs_de_mode(struct max96712_dev *dev, int enable)
{
    if (0 == enable)
    {
        // disable processing HS AND DE signals
        max96712_write(dev, 0x0B0f, 0x01);
        max96712_write(dev, 0x0c0f, 0x01);
        max96712_write(dev, 0x0d0f, 0x01);
        max96712_write(dev, 0x0e0f, 0x01);
    }
    return 0;
}

int max96712_gmsl_1_set_dbl_hven_mode(struct max96712_dev *dev, int enable)
{
    if (1 == enable)
    {
        // enable hs/vs encoding & double output
        // reg 0xb07 7 dbl 6 drs 5 bws 4 rsvd 3 hibw 2 hven 1 rsvd 0 pxl_crc
        // default 0 0 0 0 0 0 0 0
        // set to  1 0 0 0 0 1 0 0
        max96712_update_bits(dev, 0x0B07, 0x84, 0x84); // Link A dbl & hven
        max96712_update_bits(dev, 0x0C07, 0x84, 0x84); // Link B dbl & hven
        max96712_update_bits(dev, 0x0D07, 0x84, 0x84); // Link C dbl & hven
        max96712_update_bits(dev, 0x0E07, 0x84, 0x84); // Link D dbl & hven
    }
    else
    {
        // disable hs/vs encoding & double output
        max96712_update_bits(dev, 0x0B07, 0x84, 0x00); // Link A dbl & hven
        max96712_update_bits(dev, 0x0C07, 0x84, 0x00); // Link B dbl & hven
        max96712_update_bits(dev, 0x0D07, 0x84, 0x00); // Link C dbl & hven
        max96712_update_bits(dev, 0x0E07, 0x84, 0x00); // Link D dbl & hven
    }
    return 0;
}

static int max96712_gmsl_1_enable_link(struct max96712_dev *dev, u8 bits)
{
    return max96712_write(dev, 0x0006, bits);
}

static int max96712_gmsl_2_enable_link(struct max96712_dev *dev, u8 bits)
{
    bits = bits + 0xf0;
    return max96712_write(dev, 0x0006, bits);
}

int max96712_gmsl_enable_link(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, u8 bits)
{
    if (ser_gmsl_type == GMSL_1_TYPE)
        return max96712_gmsl_1_enable_link(dev, bits);
    else
        return max96712_gmsl_2_enable_link(dev, bits);
}

int max96712_gmsl_disable_link(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type)
{
    if (ser_gmsl_type == GMSL_1_TYPE)
        max96712_write(dev, 0x0006, 0x00); // disable link A B C D
    else
        max96712_write(dev, 0x0006, 0xf0); // disable link A B C D
    return 0;
}

static enum max96712_link_state max96712_gmsl_2_link_lock_state(struct max96712_dev *dev, int link_idx)
{
    int reg_val = 0x00;
    // GMSL2:  0x001a  0x000a  0x000b  0x000c bit 3  , indicates link A B C D locked states;
    int reg_addr[] = {
        0x001a, 0x000a, 0x000b, 0x000c};
    reg_val = max96712_read(dev, reg_addr[link_idx]);
    return reg_val & 0x08 ? LINK_STATE_LOCKED : LINK_STATE_NOT_LOCKED;
}

static enum max96712_link_state max96712_gmsl_1_link_lock_state(struct max96712_dev *dev, int link_idx)
{
    int reg_val = 0x00;

    // gmsl1 mode:  0x0bcb  0x0ccb  0x0dcb  0x0ecb  bit 0, indicates link A B C D locked state
    int reg_addr[] = {
        0x0bcb, 0x0ccb, 0x0dcb, 0x0ecb};
    reg_val = max96712_read(dev, reg_addr[link_idx]);
    return reg_val & 0x01 ? LINK_STATE_LOCKED : LINK_STATE_NOT_LOCKED;
}

enum max96712_link_state max96712_gmsl_link_lock_state(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link_idx)
{
    if (ser_gmsl_type == GMSL_1_TYPE)
        return max96712_gmsl_1_link_lock_state(dev, link_idx);
    else
        return max96712_gmsl_2_link_lock_state(dev, link_idx);
}

int max96712_gmsl_wait_link_locked(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link_idx)
{
    const int max_retry = 20;
    int retry = 0;
    int lock_state = LINK_STATE_NOT_LOCKED;
    for (retry = 0; retry < max_retry; ++retry)
    {
        msleep(10);
        lock_state = max96712_gmsl_link_lock_state(dev, ser_gmsl_type, link_idx);
        if (lock_state == LINK_STATE_LOCKED)
        {
            dev_info(&dev->client->dev, "link %d locked\n", link_idx);
            return 0;
        }
    }
    dev_info(&dev->client->dev, "link %d not locked, retry %d\n", link_idx, retry);

    return -1;
}

int max96712_gmsl_link_enable_and_lock(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link_idx)
{
    int rtn = 0;

    dev_info(&dev->client->dev, "enable link , link %d\n", link_idx);
    u8 bits = (1 << link_idx);
    max96712_gmsl_enable_link(dev, ser_gmsl_type, bits);
    rtn = max96712_gmsl_wait_link_locked(dev, ser_gmsl_type, link_idx);

    return rtn;
}

static int max96712_gmsl_2_video_lock_state(struct max96712_dev *dev, int video_pipe)
{
    int reg_val = 0x00;

    //  0x01dc 0x01fc 0x021c 0x023c 0x025c 0x027c 0x029c or 0x02bc bit 0
    int reg_addr[] = {
        0x01dc, 0x01fc, 0x021c, 0x023c, 0x025c, 0x027c, 0x029c, 0x02bc};
    reg_val = max96712_read(dev, reg_addr[video_pipe]);
    return reg_val & 0x01;
}

static int max96712_gmsl_1_video_lock_state(struct max96712_dev *dev, int video_pipe)
{
    // video_lock in gmsl1 mode is equivalent to serial link lock;
    return max96712_gmsl_1_link_lock_state(dev, video_pipe);
}

enum max96712_link_state max96712_gmsl_video_lock_state(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int video_pipe)
{
    if (ser_gmsl_type == GMSL_1_TYPE)
        return max96712_gmsl_1_video_lock_state(dev, video_pipe);
    else
        return max96712_gmsl_2_video_lock_state(dev, video_pipe);
}

int max96712_gmsl_wait_video_locked(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int video_pipe)
{
    enum max96712_link_state lock_state = LINK_STATE_NOT_LOCKED;
    int max_retry = 5;
    for (int i = 0; i < max_retry; i++)
    {
        lock_state = max96712_gmsl_video_lock_state(dev, ser_gmsl_type, video_pipe);
        if (lock_state == LINK_STATE_LOCKED)
            break;
        dev_info(&dev->client->dev, "video pipe %d not locked, retry %d\n", video_pipe, i);
        msleep(20);
    }

    if (lock_state != LINK_STATE_LOCKED)
    {
        dev_err(&dev->client->dev, "video pipe %d not locked\n", video_pipe);
        return -1;
    }

    return 0;
}
