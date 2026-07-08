// SPDX-License-Identifier: GPL-2.0

#ifndef __MAX96717_H__
#define __MAX96717_H__

#include <linux/i2c.h>

#define MAX96712_DPLL_FREQ 2500LL

enum max96712_type
{
    MAX96712_TYPE = 0,
    MAX96722_TYPE
};

enum max96712_pattern
{
    MAX96712_PATTERN_CHECKERBOARD = 0,
    MAX96712_PATTERN_GRADIENT,
};

enum max96712_link_state
{
    LINK_STATE_NOT_LOCKED = 0,
    LINK_STATE_LOCKED,
};

enum max96712_mipi_mode {
    MIPI_MODE_2x4LANES = 0,
    MIPI_MODE_4x2LANES
};

enum gmsl_type {
    GMSL_1_TYPE = 0,
    GMSL_2_TYPE,
};

struct max96712_dev
{
    struct device *dev;
    struct i2c_client *client;
    struct regmap *regmap;

    enum max96712_type type;
};

bool max96712_detect(struct i2c_client *client);
bool max96722_detect(struct i2c_client *client);
int max96712_set_i2c_client(struct max96712_dev *dev, struct i2c_client *client);

// called after max96712_set_i2c_client
int max96712_init_regmap(struct i2c_client *client, struct max96712_dev *dev);
int max96712_read(struct max96712_dev *dev, int reg);
int max96712_write(struct max96712_dev *dev, unsigned int reg, u8 val);
int max96712_update_bits(struct max96712_dev *dev, unsigned int reg,
                                u8 mask, u8 val);

// following functions are called after max96712_init_regmap
void max96712_reset(struct max96712_dev *dev);
int max96712_enable_vdd_ldo_regulator(struct max96712_dev *dev);
int max96712_rlms_init(struct max96712_dev *dev);
int max96712_cmu_init(struct max96712_dev *dev);
int max96712_set_video_en(struct max96712_dev *dev, u8 bits);
int max96712_set_link_rate(struct max96712_dev *dev);
int max96712_set_coax(struct max96712_dev *dev);
int max96712_set_deskew(struct max96712_dev *dev, int enable);

int max96712_yuv_mux_mode(struct max96712_dev *dev);
int max96712_crossbar_init(struct max96712_dev *dev);

void max96712_mipi_enable(struct max96712_dev *dev, bool enable);
void max96712_mipi_configure(struct max96712_dev *dev, enum max96712_mipi_mode mode);

int max96712_set_cross_vs(struct max96712_dev *dev);

int max96712_link_oneshot_reset(struct max96712_dev *dev);
int max96712_link_enable_and_lock(struct max96712_dev *dev, int link);

void max96712_pattern_enable(struct max96712_dev *dev, bool enable, enum max96712_pattern test_pattern);

int max96712_enable_video_pipe(struct max96712_dev *dev, u8 bits);

int max96712_link_software_override(struct max96712_dev *dev);
int max96712_video_pipe_2_mipi_controller(struct max96712_dev *dev, u8 bits, bool force_vc0);
int max96712_aggregation_init(struct max96712_dev *dev, u8 bits);
int max96712_framesync_init(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int fps);

int max96712_set_dbg(struct max96712_dev *dev);
#endif
