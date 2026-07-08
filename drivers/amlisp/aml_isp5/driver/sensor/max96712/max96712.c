// SPDX-License-Identifier: GPL-2.0
#include <linux/version.h>
#include <linux/regmap.h>
#include <linux/delay.h>

#include "../i2c_api.h"

#include "max96712.h"

#define MAX96712_ADDR 0x29

#define MAX96712_ID_REG 0x4a
#define MAX96712_ID 0x20

#define MAX96722_ID_REG 0x0d
#define MAX96722_ID 0xA1

// Read a register from the max96717.
static int max96712_read_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 *value)
{
    return i2c_read_a16d8(client, slave_addr, reg_addr, value);
}
#if 0
static int max96712_write_reg(struct i2c_client *client, u8 slave_addr, u16 reg_addr, u8 value)
{
    return i2c_write_a16d8(client, slave_addr, reg_addr, value);
}
#endif
bool max96712_detect(struct i2c_client *client)
{
    u8 id = 0;
    max96712_read_reg(client, MAX96712_ADDR, MAX96712_ID_REG, &id);
    return (id == MAX96712_ID);
}

bool max96722_detect(struct i2c_client *client)
{
    u8 id = 0;
    max96712_read_reg(client, MAX96712_ADDR, MAX96722_ID_REG, &id);
    return (id == MAX96722_ID);
}

int max96712_set_i2c_client(struct max96712_dev *dev, struct i2c_client *client)
{
    dev->client = client;
    dev->dev = &client->dev;
    dev->client->addr = MAX96712_ADDR;
    return 0;
}

static const struct regmap_config max96712_i2c_regmap = {
    .reg_bits = 16,
    .val_bits = 8,
    .max_register = 0x1f00,
};

int max96712_init_regmap(struct i2c_client *client, struct max96712_dev *dev)
{
    dev->regmap = devm_regmap_init_i2c(client, &max96712_i2c_regmap);
    if (IS_ERR_OR_NULL(dev->regmap))
        return -PTR_ERR(dev->regmap);
    return 0;
}

int max96712_read(struct max96712_dev *dev, int reg)
{
    int ret, val;

    ret = regmap_read(dev->regmap, reg, &val);
    if (ret)
    {
        dev_err(&dev->client->dev, "read 0x%04x failed, ret = %x\n", reg, ret);
        return ret;
    }

    return val;
}

int max96712_write(struct max96712_dev *dev, unsigned int reg, u8 val)
{
    int ret;
    int max_retry = 5;

    do
    {
        ret = regmap_write(dev->regmap, reg, val);
        if (ret == 0)
            return ret;
        max_retry--;
        msleep(2);
    } while (max_retry);

    dev_err(&dev->client->dev, "write 0x%04x failed\n", reg);
    return ret;
}

int max96712_update_bits(struct max96712_dev *dev, unsigned int reg,
                                u8 mask, u8 val)
{
    int ret;
    int max_retry = 5;

    do
    {
        ret = regmap_update_bits(dev->regmap, reg, mask, val);
        if (ret == 0)
            return ret;
        max_retry--;
        msleep(2);
    } while (max_retry);

    dev_err(&dev->client->dev, "update 0x%04x failed\n", reg);
    return ret;
}

static int max96712_write_bulk(struct max96712_dev *dev, unsigned int reg,
                               const void *val, size_t val_count)
{
    int ret;

    ret = regmap_bulk_write(dev->regmap, reg, val, val_count);
    if (ret)
        dev_err(&dev->client->dev, "bulk write 0x%04x failed\n", reg);

    return ret;
}

static int max96712_write_bulk_value(struct max96712_dev *dev,
                                     unsigned int reg, unsigned int val,
                                     size_t val_count)
{
    unsigned int i;
    u8 values[4];

    for (i = 1; i <= val_count; i++)
        values[i - 1] = (val >> ((val_count - i) * 8)) & 0xff;

    return max96712_write_bulk(dev, reg, &values, val_count);
}

void max96712_reset(struct max96712_dev *dev)
{
    // reset max96712
    // this is equivalent to toggling the PWDNB pin.
    // bit self-clears after reset
    max96712_update_bits(dev, 0x13, 0x40, 0x40);
    msleep(20);
}

// internal LDO regulator.
// core works at 1v.
// if Vdd < 1.1v and CAP_Vdd < 1.05v, internal LDO regulator will be automatically disabled.
// if connect 1.2v 5% to Vdd, should enable internal LDO regulator.
int max96712_enable_vdd_ldo_regulator(struct max96712_dev *dev)
{
    max96712_write(dev, 0x0017, 0x14); // enable REG_ENABLE
    max96712_write(dev, 0x0019, 0x94); // enable REG_MNL
    return 0;
}

int max96712_rlms_init(struct max96712_dev *dev)
{
    // no document for these registers.
    // support from vendor. works well.
    max96712_write(dev, 0x1445, 0x00);
    max96712_write(dev, 0x1545, 0x00);
    max96712_write(dev, 0x1645, 0x00);
    max96712_write(dev, 0x1745, 0x00);
    max96712_write(dev, 0x14d1, 0x03);
    max96712_write(dev, 0x15d1, 0x03);
    max96712_write(dev, 0x16d1, 0x03);
    max96712_write(dev, 0x17d1, 0x03);
    return 0;
}

int max96712_cmu_init(struct max96712_dev *dev)
{
    // no document for these registers.
    // support from vendor. works well.
    max96712_write(dev, 0x6c2, 0x10);
    return 0;
}

int max96712_set_video_en(struct max96712_dev *dev, u8 bits)
{
    max96712_write(dev, 0x0004, bits);
    return 0;
}

int max96712_set_link_rate(struct max96712_dev *dev)
{
    max96712_write(dev, 0x0010, 0x11);
    max96712_write(dev, 0x0011, 0x11);
    return 0;
}

int max96712_set_coax(struct max96712_dev *dev)
{
    max96712_write(dev, 0x0022, 0xff); // using coax cable
    return 0;
}

int max96712_set_deskew(struct max96712_dev *dev, int enable)
{
    // enable initial de-skew packets with the minimum width 32k ui
    // on controller 1 for port A;

    // 0x903 & 0x904 for mipi TX0; initial de-skew and period de-skew.
    // 0x943 & 0x44  for mipi tx1;
    if (enable)
    {
        // bit [7] enable initial de-skew;
        // bit [5] trigger manual initial de-skew. work only on bit[4] == 1;
        // bit [4] manual initial de-skew on/off;
        // bit [2:0] 0b000. initial de-skew width 1x32k UI;
        //       max 0b111  initial de-skew width 8*32k UI;
        max96712_write(dev, 0x0943, 0x80);
        // bit 7 1 enable periodic de-skew.
        // bit 6 0 rise edge of vs
        // bit 5:3 0b000. every frame;
        // bit 2:0 0b111. de-skew width 1x8k UI;
        max96712_write(dev, 0x0944, 0x87);
        pr_info("enable initial & periodic de-skew");
    }
    else
    {
        max96712_write(dev, 0x0943, 0x00);
        max96712_write(dev, 0x0944, 0x00);
        pr_info("disable initial & periodic de-skew");
    }
    // periodic de-skew is disabled.
    return 0;
}

int max96712_yuv_mux_mode(struct max96712_dev *dev)
{
    max96712_write(dev, 0x041a, 0xf0);
    return 0;
}

int max96712_crossbar_init(struct max96712_dev *dev)
{
    // d2 ~ d9 --> d0 ~ d7
    //====== vrx 0 ===========
    max96712_write(dev, 0x01c0, 0X02);
    max96712_write(dev, 0x01c1, 0X03);
    max96712_write(dev, 0x01c2, 0X04);
    max96712_write(dev, 0x01c3, 0X05);
    max96712_write(dev, 0x01c4, 0X06);
    max96712_write(dev, 0x01c5, 0X07);
    max96712_write(dev, 0x01c6, 0X08);
    max96712_write(dev, 0x01c7, 0X09);

    //====== vrx 1 ===========
    max96712_write(dev, 0x01e0, 0X02);
    max96712_write(dev, 0x01e1, 0X03);
    max96712_write(dev, 0x01e2, 0X04);
    max96712_write(dev, 0x01e3, 0X05);
    max96712_write(dev, 0x01e4, 0X06);
    max96712_write(dev, 0x01e5, 0X07);
    max96712_write(dev, 0x01e6, 0X08);
    max96712_write(dev, 0x01e7, 0X09);

    //====== vrx 2 ===========
    max96712_write(dev, 0x0200, 0X02);
    max96712_write(dev, 0x0201, 0X03);
    max96712_write(dev, 0x0202, 0X04);
    max96712_write(dev, 0x0203, 0X05);
    max96712_write(dev, 0x0204, 0X06);
    max96712_write(dev, 0x0205, 0X07);
    max96712_write(dev, 0x0206, 0X08);
    max96712_write(dev, 0x0207, 0X09);

    //====== vrx 3 ===========
    max96712_write(dev, 0x0220, 0X02);
    max96712_write(dev, 0x0221, 0X03);
    max96712_write(dev, 0x0222, 0X04);
    max96712_write(dev, 0x0223, 0X05);
    max96712_write(dev, 0x0224, 0X06);
    max96712_write(dev, 0x0225, 0X07);
    max96712_write(dev, 0x0226, 0X08);
    max96712_write(dev, 0x0227, 0X09);

    return 0;
}

void max96712_mipi_enable(struct max96712_dev *dev, bool enable)
{
    if (enable)
        dev_info(&dev->client->dev, "enable mipi");
    else
        dev_info(&dev->client->dev, "disable mipi");

    if (enable)
    {
        max96712_update_bits(dev, 0x40b, 0x02, 0x02); // bit 1 csi_out_en = 1;
        max96712_update_bits(dev, 0x8a0, 0x80, 0x80); // bit 7 force_csi_out_en = 1
    }
    else
    {
        max96712_update_bits(dev, 0x8a0, 0x80, 0x00); // bit 7 bit 7 force_csi_out_en = 0
        max96712_update_bits(dev, 0x40b, 0x02, 0x00); // bit 1 csi_out_en = 0
    }
}

static void max96712_mipi_dphy_4x2lanes(struct max96712_dev *dev)
{
    dev_info(&dev->client->dev, "%s in ", __func__);

    // Select 4x2 mode
    max96712_write(dev, 0x8a0, 0b00000001);

    // Configure lane mapping for PHY0 and PHY1
    // ob0100 0100

    // controller 0 & 1 setting
    // for 4x2 and 1xb4 & 2x2 mode: controller 1 is mapped to phy1( controller 0 is mapped to phy0);
    // phy1 d1 to lane 1, phy1 d0 to lane 0; phy0 d1 to lane 1; phy0 d0 to lane 0
    max96712_write(dev, 0x8a3, 0x44);

    /* dphy mode - Configure a 2-lane DPHY using PHY0. */
    max96712_write(dev, 0x90a, 0b01000000);
    /* dphy mode - Configure a 2-lane DPHY using PHY1*/
    max96712_write(dev, 0x94a, 0x40);
}

static void max96712_mipi_dphy_2x4lanes(struct max96712_dev *dev)
{
    dev_info(&dev->client->dev, "%s in ", __func__);
    // Select 2x4 mode
    max96712_write(dev, 0x8a0, 0x04);

    // enable output phy
    max96712_write(dev, 0x8a2, 0xf4);

    // Configure lane mapping for PHY0 and PHY1
    // ob1110 0100

    // controller 1 setting
    // for 4x2 and 1xb4 & 2x2 mode: controller 1 is mapped to phy1( controller 0 is mapped to phy0);
    // note: controller 1 is mapped to phy0 and phy1 for 2x4 mode and 1x4a mode; controller 0 is unused.
    // phy1 d1 to lane 3, phy1 d0 to lane 2; phy0 d1 to lane 1; phy0 d0 to lane 0
    max96712_write(dev, 0x8a3, 0xe4);

    // controller 2 setting
    // note:controller 2 is mapped to phy2 and phy3 for 2x4 mode and 1x4b mode; controller 2 is unused.
    // phy3 d1 to lane 3, phy3 d0 to lane 2; phy2 d1 to lane 1; phy2 d0 to lane 0
    max96712_write(dev, 0x8a4, 0xe4);

    max96712_write(dev, 0x90a, 0xc0); // 4 lanes
    max96712_write(dev, 0x94a, 0xc0);
    max96712_write(dev, 0x98a, 0xc0);
    max96712_write(dev, 0x9ca, 0xc0);
}

static void max96712_mipi_dpll(struct max96712_dev *dev, unsigned int dpll_freq)
{
    dev_info(&dev->client->dev, "%s in ", __func__);

    // put dpll in reset before changing mipi lane rate.
    max96712_write(dev, 0x1d00, 0xf4); // controller 1
    max96712_write(dev, 0x1e00, 0xf4); // controller 2

    // Set link frequency for phy 0 1 2 3
    max96712_write(dev, 0x0415, 0xe0 + (MAX96712_DPLL_FREQ / 100));
    max96712_write(dev, 0x0418, 0xe0 + (MAX96712_DPLL_FREQ / 100));

    // release reset after dpll.
    max96712_write(dev, 0x1d00, 0xf5); // controller 1
    max96712_write(dev, 0x1e00, 0xf5); // controller 2
}

static void max96712_mipi_polarity(struct max96712_dev *dev)
{
}

void max96712_mipi_configure(struct max96712_dev *dev, enum max96712_mipi_mode mode)
{
    if (MIPI_MODE_4x2LANES == mode)
    {
        max96712_mipi_dphy_4x2lanes(dev);
    }
    else if (MIPI_MODE_2x4LANES == mode)
    {
        max96712_mipi_dphy_2x4lanes(dev);
    }

    max96712_mipi_polarity(dev);

    max96712_mipi_dpll(dev, MAX96712_DPLL_FREQ);
}

int max96712_set_cross_vs(struct max96712_dev *dev)
{
    max96712_write(dev, 0x01d9, 0x59);
    max96712_write(dev, 0x01f9, 0x59);
    max96712_write(dev, 0x0219, 0x59);
    max96712_write(dev, 0x0239, 0x59);
    return 0;
}

int max96712_link_oneshot_reset(struct max96712_dev *dev)
{
    max96712_write(dev, 0x0018, 0b00001111);
    msleep(100);
    return 0;
}

void max96712_pattern_enable(struct max96712_dev *dev, bool enable, enum max96712_pattern test_pattern)
{
    const u32 h_active = 1920;
    const u32 h_fp = 88;
    const u32 h_sw = 44;
    const u32 h_bp = 148;
    const u32 h_tot = h_active + h_fp + h_sw + h_bp;

    const u32 v_active = 1080;
    const u32 v_fp = 4;
    const u32 v_sw = 5;
    const u32 v_bp = 36;
    const u32 v_tot = v_active + v_fp + v_sw + v_bp;

    if (!enable)
    {
        max96712_write(dev, 0x1051, 0x00);
        max96712_write(dev, 0x1050, 0x03);
        return;
    }

    /* PCLK 75MHz. */
    max96712_write(dev, 0x0009, 0x01);

    /* Configure Video Timing Generator for 1920x1080 @ 30 fps. */
    max96712_write_bulk_value(dev, 0x1052, 0, 3);
    max96712_write_bulk_value(dev, 0x1055, v_sw * h_tot, 3);
    max96712_write_bulk_value(dev, 0x1058,
                              (v_active + v_fp + +v_bp) * h_tot, 3);
    max96712_write_bulk_value(dev, 0x105b, 0, 3);
    max96712_write_bulk_value(dev, 0x105e, h_sw, 2);
    max96712_write_bulk_value(dev, 0x1060, h_active + h_fp + h_bp, 2);
    max96712_write_bulk_value(dev, 0x1062, v_tot, 2);
    max96712_write_bulk_value(dev, 0x1064,
                              h_tot * (v_sw + v_bp) + (h_sw + h_bp), 3);
    max96712_write_bulk_value(dev, 0x1067, h_active, 2);
    max96712_write_bulk_value(dev, 0x1069, h_fp + h_sw + h_bp, 2);
    max96712_write_bulk_value(dev, 0x106b, v_active, 2);

    /* Generate VS, HS and DE in free-running mode. */
    max96712_write(dev, 0x1050, 0xfb);

    /* Configure Video Pattern Generator. */
    if (test_pattern == MAX96712_PATTERN_CHECKERBOARD)
    {
        /* Set checkerboard pattern size. */
        max96712_write(dev, 0x1074, 0x3c); // repeat count of color A. pixels
        max96712_write(dev, 0x1075, 0x3c); // repeat count of color B. pixels
        max96712_write(dev, 0x1076, 0x3c); // line height, pixels.

        /* Set checkerboard pattern colors. */
        max96712_write_bulk_value(dev, 0x106e, 0x000000, 3);
        max96712_write_bulk_value(dev, 0x1071, 0xffffff, 3);

        /* Generate checkerboard pattern. */
        max96712_write(dev, 0x1051, 0x10);
    }
    else
    {
        /* Set gradient increment. */
        max96712_write(dev, 0x106d, 0x8);

        /* Generate gradient pattern. */
        max96712_write(dev, 0x1051, 0xa0);
    }
}

int max96712_enable_video_pipe(struct max96712_dev *dev, u8 bits)
{
    max96712_write(dev, 0x00f0, 0X62);
    max96712_write(dev, 0x00f1, 0Xea);

    max96712_write(dev, 0x00f4, bits); // enable video pipe 01
    return 0;
}

// software override. manually set DT VC & BPP for incoming data.
// GMSL 1 serializer in parallel mode( serializer with a parallel camera)
// DT & BPP must be adjusted together.
int max96712_link_software_override(struct max96712_dev *dev)
{
    dev_info(&dev->client->dev, "video pipe 0 1 2 3. software override");
    dev_info(&dev->client->dev, "vc 0; dt 0x1e(yuv422 8 bit); bpp 0x08;");

    // video pipe 0. software override BPP 7:3
    // Warning: datasheet : 0x10 is for DT 0x1E. 0x8 is for DT 0x2A, 0X10 ~ 0X12, 0x31 ~ 0x37.
    //          from vendor: BPP 0x08 & DT 0x1E, it works.
    max96712_write(dev, 0x040b, 0x40); //   7:3 0x08
    // video pipe 1 2 3. software override BPP is 0x08
    // 4:0 is 0x08; [7:5][1:0]  is 0x08; 6:0 is 0x08
    max96712_write(dev, 0x0411, 0b01001000); // 0b 0100 1000 ; 0x48
    max96712_write(dev, 0x0412, 0b00100000); // 0b 001000 00; 0x20

    // video pipe 0 1 2 3. software override VC
    max96712_write(dev, 0x040c, 0x00);
    max96712_write(dev, 0x040d, 0x00);

    // video pipe 0 1 2 3. software override DT. data type is 0x1e. yuv 422 8 bit.
    max96712_write(dev, 0x040e, 0b01011110); // 0x5e
    max96712_write(dev, 0x040f, 0b01111110); // 0x7e
    max96712_write(dev, 0x0410, 0b01111010); // 0x7a

    return 0;
}

int max96712_video_pipe_2_mipi_controller(struct max96712_dev *dev, u8 bits, bool force_vc0)
{
    if (bits & 1) {
        dev_info(&dev->client->dev, " video pipe 0 -> controller 1 \n");
        u8 vc_base = force_vc0 ? 0x00 : 0x00;
        //=========  video pipi 0 =====================
        // enable 3 mapping block for video pipe 0.
        // mapping block 0 1 2 is enabled.
        max96712_write(dev, 0x090b, 0X07);

        // 0b00 01 01 01
        //  3 mapping blocks' dest is mipi controller 1
        max96712_write(dev, 0x092d, 0X15);

        // set src and dst for mapping blocks.
        max96712_write(dev, 0x090d, 0X1E); // mapping block 0. transfer dt 1e vc0 data
        max96712_write(dev, 0x090E, vc_base + 0X1E);

        max96712_write(dev, 0x090f, 0X00); // mapping block 1. transfer frame start vc0 data
        max96712_write(dev, 0x0910, vc_base + 0X00);

        max96712_write(dev, 0x0911, 0X01); // mapping block 2. transfer frame end vc0 data.
        max96712_write(dev, 0x0912, vc_base + 0X01);
    }
    if (bits & 2) {
        dev_info(&dev->client->dev, " video pipe 1 -> controller 1 \n");
        u8 vc_base = force_vc0 ? 0x00 : 0x40;
        //=========  video pipi 1 =====================
        // enable 3 mapping block for video pipe 0.
        // mapping block 0 1 2 is enabled.
        max96712_write(dev, 0x094b, 0X07);

        // 0b00 01 01 01
        //  3 mapping blocks' dest is mipi controller 1
        max96712_write(dev, 0x096d, 0X15);

        // set src and dst for mapping blocks.
        max96712_write(dev, 0x094d, 0X1E); // mapping block 0. transfer dt 1e vc1 data
        max96712_write(dev, 0x094E, vc_base + 0X1E);

        max96712_write(dev, 0x094f, 0X00); // mapping block 1. transfer frame start vc1 data
        max96712_write(dev, 0x0950, vc_base + 0X00);

        max96712_write(dev, 0x0951, 0X01); // mapping block 2. transfer frame end vc1 data.
        max96712_write(dev, 0x0952, vc_base + 0X01);
    }
    if (bits & 4) {
        dev_info(&dev->client->dev, " video pipe 2 -> controller 1 \n");
        u8 vc_base = force_vc0 ? 0x00 : 0x80;
        //=========  video pipi 2 =====================
        // enable 3 mapping block for video pipe 0.
        // mapping block 0 1 2 is enabled.
        max96712_write( dev, 0x098b, 0X07);

        //0b00 01 01 01
        // 3 mapping blocks' dest is mipi controller 1
        max96712_write( dev, 0x09ad, 0X15);

        // set src and dst for mapping blocks.
        max96712_write( dev, 0x098d, 0X1E); // mapping block 0. transfer dt 1e vc0 data
        max96712_write( dev, 0x098E, vc_base + 0X1E);

        max96712_write( dev, 0x098f, 0X00); // mapping block 1. transfer frame start vc0 data
        max96712_write( dev, 0x0990, vc_base + 0X00);

        max96712_write( dev, 0x0991, 0X01); // mapping block 2. transfer frame end vc0 data.
        max96712_write( dev, 0x0992, vc_base + 0X01);
    }
    if (bits & 8) {
        dev_info(&dev->client->dev, " video pipe 3 -> controller 1 \n");
        u8 vc_base = force_vc0 ? 0x00 : 0xC0;
        //=========  video pipi 3 =====================
        // enable 3 mapping block for video pipe 0.
        // mapping block 0 1 2 is enabled.
        max96712_write( dev, 0x09cb, 0X07);

        //0b00 01 01 01
        // 3 mapping blocks' dest is mipi controller 1
        max96712_write( dev, 0x09ed, 0X15);

        // set src and dst for mapping blocks.
        max96712_write( dev, 0x09cd, 0X1E); // mapping block 0. transfer dt 1e vc0 data
        max96712_write( dev, 0x09cE, vc_base + 0X1E);

        max96712_write( dev, 0x09cf, 0X00); // mapping block 1. transfer frame start vc0 data
        max96712_write( dev, 0x09d0, vc_base + 0X00);

        max96712_write( dev, 0x09d1, 0X01); // mapping block 2. transfer frame end vc0 data.
        max96712_write( dev, 0x09d2, vc_base + 0X01);
    }
    return 0;
}

/*
 * GPIO block communicate and re-generate state changes of GPIO pins from one side to the other side.
 * gpio pin mapping: GPIO pin ID assignment.
 * each GPIO input    is assigned a pin ID that is included in the packet sent across the link.
 * by default, the GPIO mapping is 0-9 1-1. the mapping can be changed.
 *
 * a gpio tunnel can be setup in the forward (serializer to deserializer) direction. or reverse (deserializer to serializer) direction.
 * gpio packet is created and transmitted on the GMSL2 link when a rising on falling edge occurs at a GPI pin.
 *
 * each GPI is assigned a pin ID.
 */

/*
 * 2 fsync methods: internal frame sync and external frame sync.
 * internal frame sync: the sync signal frequency must be specified in terms of : 1. the image sensor's PCLK; 2. the on board crystal clk (25Mhz)
 * external frame sync: the Des forwards a sync signal generated by a soc.
 *
 * in GMSL2, any of the GPIO can be used as a fsync signal.
 */
int max96712_framesync_init(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int fps)
{
    u32 fps_div = 0;
    // enable internal fsync generation. manual mode.
    // 0x04 0b0000 01 00
    // bit 1:0 == 00 manual framesync method.
    // bit 3:2 == 01 framesync generation is on. GPIO is used as fsync output and drives a slave device.
    // bit 4 - 0 . use VS from source.
    // bit 5 - 0 - works only when bit 3:2 = 0b01.select gpio to output fsync signal.
    //             0 - MFP2.   1 - MFP10
    // bit 6 select FSYNC falling transition. 0 - set at the middle of frame.
    // bit 7 - 0 . do not reset framesync generation.
    max96712_write(dev, 0x04a0, 0x04);

    // turn off auto master link selection.
    // bit 7:5 - 0b000 video 0 is selected as master.
    max96712_write(dev, 0x04a2, 0x00);

    // disable overlap window
    max96712_write(dev, 0x04aa, 0x00);
    max96712_write(dev, 0x04ab, 0x00);

    // set to use 25Mhz xtal. AUTO_FS_LINKS = 0, FS_USE_XTAL = 1. FS_LINK_x[3:0] = 0
    // 0xC0  0b11000000
    // bit 7 - 0 -  type of FSYNC signal is GMSL 2 type
    // bit 6 - 1 -  using crystal oscillator clk to generate fsync. FS_USE_XTAL = 1.
    // bit 4 - 0 -  AUTO_FS_LINKS = 0. include links selected by bit[3:0]
    // bit 3:0 0b0000 do not include any link in frame generation.
    if (ser_gmsl_type == GMSL_1_TYPE)
    {
        max96712_write(dev, 0x04af, 0x40);
    }
    else
    {
        max96712_write(dev, 0x04af, 0xc0);
    }

    fps_div = 25000000 / fps;
    dev_info(&dev->client->dev, " fsync using %d fps\n", fps);

    max96712_write(dev, 0x04a7, (fps_div & 0xff0000) >> 16);
    max96712_write(dev, 0x04a6, (fps_div & 0xff00) >> 8);
    max96712_write(dev, 0x04a5, fps_div & 0xff);

    if (ser_gmsl_type == GMSL_1_TYPE)
    {
        // enable FSYNC transmission to serializer.
        // select GPI_1 to serializer. framesync enabled.
        // 0x71 - 0b01 1 1 0001 - enable fsync signal transmission
        // 0x61 - 0b01 1 0 0001 - disable fsync signal transmission

        // bit 7:6 - GPI_SEL is 0b01. GPI_1
        // bit 5 - GPI_EN enable GPI_to_GPO signal transmission
        // bit 4 - en fsync signal transmission.
        // bit 3 -  rsv - 0.
        // bit 2 - packet-based control-channel mode - 0
        // bit 1:0 control channel CRC length. 0b01 - 5 bit.
        max96712_write(dev, 0x0b08, 0x71);
        max96712_write(dev, 0x0c08, 0x71);
        max96712_write(dev, 0x0d08, 0x71);
        max96712_write(dev, 0x0e08, 0x71);
    }
    else
    {
        // 0x40  0b01000 000
        // bit 7 - 3 -  gpio id used for fsync signal. 0b01000 = 0x8
        // bit 2 - 0 - fsync err report threshold. 0b000 1 error.
        max96712_write(dev, 0x04b1, 0x40);
    }

    dev_info(&dev->client->dev, "frame sync config done\n");
    return 0;
}

int max96712_aggregation_init(struct max96712_dev *dev, u8 bits)
{
    // 4wxh, video 0 as master. using video 0 1 2 3
    // wx4h, since it is line-interleaved, for image show, also been treated as 4wxh
    // difference is in mipi transmission, line width is different. frame total lines is different.
    dev_info(&dev->client->dev, "aggregation using 0x%02x  - 0x0F for wx4h(line-interleaved), 0x8F for 4wxh\n", bits);
    max96712_write(dev, 0x0971, bits);
    return 0;
}

int max96712_set_dbg(struct max96712_dev *dev)
{
    // reg FA.
    // 6 de en 5 hs en 4 vs en 2:0 hvd sel
    // enable de hs vs out to gpio.
    // which pipe's de hs vs.

    // read 0x01dc bit 1. video pipe 0 lock status         1  video channel 0 is locked.

    // read reg 0x08d0 0x08d1
    // controller 0/1/2/3 packet count. -                    0x00 mipi 没有发送 packet

    // read reg 0x04b6. bit 6 means frame sync locked.      -没有使用fsync.仅使用linkA 接一个相机.

    // read reg 0x040a. check whether there is error       - 0x00 没有错误

    // check reg 0x11f0 ~ 0x11f2 whether there is de hs vs det- 0x00. 没有 de hs vs.
    return 0;
}
