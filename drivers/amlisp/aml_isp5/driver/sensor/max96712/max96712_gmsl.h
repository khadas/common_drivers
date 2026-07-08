// SPDX-License-Identifier: GPL-2.0

#ifndef __MAX96712_GMSL_H__
#define __MAX96712_GMSL_H__

#include "max96712.h"

int max96712_gmsl_1_set_him_mode(struct max96712_dev *dev, int enable);
int max96712_gmsl_1_set_hs_de_mode(struct max96712_dev *dev, int enable);
int max96712_gmsl_1_set_dbl_hven_mode(struct max96712_dev *dev, int enable);

enum max96712_link_state max96712_gmsl_link_lock_state(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link_idx);
int max96712_wait_link_locked(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link_idx);

enum max96712_link_state max96712_gmsl_video_lock_state(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int video_pipe);

int max96712_gmsl_wait_video_locked(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int video_pipe);


int max96712_gmsl_enable_link(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, u8 bits);
int max96712_gmsl_disable_link(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type);

int max96712_gmsl_link_enable_and_lock(struct max96712_dev *dev, enum gmsl_type ser_gmsl_type, int link);

#endif // __MAX96712_GMSL_H__
