// SPDX-License-Identifier: GPL-2.0

#ifndef __MAX96717_H__
#define __MAX96717_H__

#include <linux/i2c.h>

#include "serializer.h"

int max96717_init(struct serializer_dev *dev, int link_idx);

#endif // __MAX96717_H__
