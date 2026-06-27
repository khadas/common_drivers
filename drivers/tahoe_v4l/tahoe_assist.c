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

#include "tahoe_assist.h"

int instance_info[MAX_INSTANCE] = {0};
s32 g_print_level = LOG_ERROR;

void set_instance_valid(int id,bool bvalid) {
    if (id < 0 || id >= MAX_INSTANCE) {
        enc_pr(LOG_ERROR,"set_instance_valid,id invalid:%d",id);
        return;
    }
   // venc_lock();
    instance_info[id] = bvalid;
    enc_pr(LOG_INFO,"set_instance_valid %d %d",id,bvalid);
   // venc_unlock();
}

bool find_valid_id(int *id) {
    bool bfind = false;
    for (int i = 0;i < MAX_INSTANCE;i++) {
        if (instance_info[i] == 0) {
            (*id) = i;
            bfind = true;
            set_instance_valid(i,true);
            enc_pr(LOG_INFO,"%d find valid instance id:%d",instance_info[i],i);
            break;
        }
    }
    return bfind;
}

int get_cur_instance(void) {
    int num = 0;
  //  venc_lock();
    for (int i = 0;i < MAX_INSTANCE;i++) {
        if (instance_info[i] != 0) {
            num++;
        }
    }
  //  venc_unlock();
    enc_pr(LOG_INFO,"get_cur_instance %d",num);
    return num;
}

uint8_t find_valid_chn_cnt(void) {
    uint8_t cnt = 0;
    for (int i = 0;i < MAX_INSTANCE;i++) {
        if (instance_info[i] == 1) {
            cnt++;
        }
    }
    enc_pr(LOG_INFO,"now have %d instance running",cnt);
    return cnt;
}