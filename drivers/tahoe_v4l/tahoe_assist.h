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

#ifndef __TAHOE_ASSIST_H_
#define __TAHOE_ASSIST_H_

#include <linux/types.h>
#include <linux/kernel.h>


#define LOG_ALL 0
#define LOG_INFO 1
#define LOG_DEBUG 2
#define LOG_ERROR 3

#define MAX_INSTANCE  4

extern s32 g_print_level;
#define enc_pr(level, x...) \
    do { \
        if (level >= g_print_level) \
            printk(x); \
    } while (0)



void set_instance_valid(int id,bool bvalid);
bool find_valid_id(int *id);
int get_cur_instance(void);
uint8_t find_valid_chn_cnt(void);


#endif