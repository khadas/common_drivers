// SPDX-License-Identifier: GPL-2.0

#ifndef __MAX96705_H__
#define __MAX96705_H__

#include <linux/i2c.h>

#include "serializer.h"

int max96705_init(struct serializer_dev *dev, int link_idx);

#endif // __MAX96705_H__
