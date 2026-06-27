/*
 * Copyright (C) 2017 Amlogic, Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * Description:
 */

#ifndef __TAHOE_HW_H_
#define __TAHOE_HW_H_

#include <linux/types.h>
#include "tahoe_assist.h"
#include "tahoe_common.h"


#define tahoe_reg_read(dev,addr) readl((void __iomem *)(dev->s_tahoe_register.virt_addr + addr))

#define tahoe_reg_write(dev,addr, val)  writel((u32)val, (void __iomem *)(dev->s_tahoe_register.virt_addr + addr))


int tahoe_load_fw(struct tahoe_device *dev, const char *fw_name);
int tahoe_boot(struct tahoe_device *dev);
void create_channel(struct tahoe_device *dev,struct tahoe_inst *pinst);
void encode_header(struct tahoe_device *dev, struct tahoe_inst *inst);
void dynamic_parameter_set(struct tahoe_device *dev,struct tahoe_param *param);
void encode_one_frame(struct tahoe_device *dev,struct tahoe_inst *pinst);
void vrisc_reset(struct tahoe_device *dev);
void destroy_channel(struct tahoe_device *dev, struct tahoe_inst *pinst);
void tahoe_top_sw_reset(struct tahoe_device *dev);
int get_header(struct tahoe_device *dev, struct tahoe_inst *inst);
void ds_config(struct tahoe_device *dev);

#endif