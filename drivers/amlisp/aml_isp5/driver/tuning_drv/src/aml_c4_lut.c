/*
 * Copyright (C) 2019-2024 Amlogic, Inc. All rights reserved.
 *
 * All information contained herein is Amlogic confidential.
 *
 * This software is provided to you pursuant to Software License Agreement
 * (SLA) with Amlogic Inc ("Amlogic"). This software may be used
 * only in accordance with the terms of this agreement.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification is strictly prohibited without prior written permission from
 * Amlogic.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <linux/kernel.h>

#include "aml_c4_lut.h"
#include "aml_c4_connection.h"

struct lut_list {
    u32 addr_addr;
    u32 data_addr;
    u32 lut_len;
    u32 reg_len;
    void (*read_lut)(u32 addr, u32 data_addr, u32 *data, u32 len);
    void (*write_lut)(u32 addr, u32 data_addr, u32 *data, u32 len);
};

static void read_lblc_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = system_hw_read_32(data_addr);
        data[4 * i + 0] = hw_data & 0xff;
        data[4 * i + 1] = (hw_data >> 8) & 0xff;
        data[4 * i + 2] = (hw_data >> 16) & 0xff;
        data[4 * i + 3] = (hw_data >> 24) & 0xff;
    }
}

static void write_lblc_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = (data[4 * i + 0] & 0xff) |
                  ((data[4 * i + 1] & 0xff) << 8) |
                  ((data[4 * i + 2] & 0xff) << 16) |
                  ((data[4 * i + 3] & 0xff) << 24);
        system_hw_write_32(data_addr, hw_data);
    }
}

static void read_normal32_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++)
        data[i] = system_hw_read_32(data_addr);
}

static void write_normal32_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++)
        system_hw_write_32(data_addr, data[i]);
}

static void read_gtm_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data, sum = 0;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 129 / 2; i++) {
        hw_data = system_hw_read_32(data_addr);
        data[2 * i + 0] = hw_data & 0xffff;
        data[2 * i + 1] = (hw_data >> 16) & 0xffff;
        sum += hw_data;
    }

    hw_data = system_hw_read_32(data_addr);
    data[128] = hw_data & 0xfff;
    sum += hw_data;
}


static void write_gtm_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data, sum = 0;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 129 / 2; i++) {
        hw_data = (data[2 * i + 0] & 0xffff) | ((data[2 * i + 1] & 0xffff) << 16);
        system_hw_write_32(data_addr, hw_data);
        sum += hw_data;
    }

    hw_data = data[128] & 0xffff;
    system_hw_write_32(data_addr, hw_data);
    sum += hw_data;
}

static void read_lns_rad_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data, sum = 0;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 24; j++) {
            hw_data = system_hw_read_32(data_addr);
            data[2*j + 0] = hw_data & 0xffff;
            data[2*j + 1] = (hw_data >> 16) & 0xffff;
            sum += hw_data;
        }

        hw_data = system_hw_read_32(data_addr);
        data[2*j + 0] = hw_data & 0xffff;
        sum += hw_data;
    }
}

static void write_lns_rad_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data, sum = 0;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 24; j++) {
            hw_data = (data[2*j + 0] & 0xffff) |
                ((data[2*j + 1] & 0xffff)  << 16);
            system_hw_write_32(data_addr, hw_data);
            sum += hw_data;
        }

        hw_data = data[2*j + 0] & 0xffff;
        system_hw_write_32(data_addr, hw_data);
        sum += hw_data;
    }
}

static void read_lns_mesh_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 768; j++) {
           hw_data = system_hw_read_32(data_addr);
           data[4 * i] = hw_data & 0xff;
           data[4 * i + 1] = (hw_data >> 8) & 0xff;
           data[4 * i + 2] = (hw_data >> 16) & 0xff;
        }
    }
}

static void write_lns_mesh_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 768; j++) {
            hw_data = (data[4 * i] & 0xff) |
                      ((data[4 * i + 1] & 0xff) << 8) |
                      ((data[4 * i + 2] & 0xff) << 16);
            system_hw_write_32(data_addr, hw_data);
        }
    }
}

static void read_ae_stat_blk_wet_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++)
    {
        hw_data = system_hw_read_32(data_addr);
        data[8 * i] = hw_data & 0xf;
        data[8 * i + 1] = (hw_data >> 4) & 0xf;
        data[8 * i + 2] = (hw_data >> 8) & 0xf;
        data[8 * i + 3] = (hw_data >> 12) & 0xf;
        data[8 * i + 4] = (hw_data >> 16) & 0xf;
        data[8 * i + 5] = (hw_data >> 20) & 0xf;
        data[8 * i + 6] = (hw_data >> 24) & 0xf;
        data[8 * i + 7] = (hw_data >> 28) & 0xf;
    }

    hw_data = system_hw_read_32(data_addr);
    data[8 * i] = hw_data & 0xf;
    data[8 * i + 1] = (hw_data >> 4) & 0xf;
    data[8 * i + 2] = (hw_data >> 8) & 0xf;
    data[8 * i + 3] = (hw_data >> 12) & 0xf;
    data[8 * i + 4] = (hw_data >> 16) & 0xf;
    data[8 * i + 5] = (hw_data >> 20) & 0xf;
    data[8 * i + 6] = (hw_data >> 24) & 0xf;
}

static void write_ae_stat_blk_wet_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = (data[8 * i] & 0xf) |
           ((data[8 * i + 1] & 0xf) << 4) |
           ((data[8 * i + 2] & 0xf) << 8) |
           ((data[8 * i + 3] & 0xf) << 12) |
           ((data[8 * i + 4] & 0xf) << 16) |
           ((data[8 * i + 5] & 0xf) << 20) |
           ((data[8 * i + 6] & 0xf) << 24) |
           ((data[8 * i + 7] & 0xf) << 28);
        system_hw_write_32(data_addr, hw_data);
    }
    hw_data = (data[8 * i] & 0xf) |
   ((data[8 * i + 1] & 0xf) << 4) |
   ((data[8 * i + 2] & 0xf) << 8) |
   ((data[8 * i + 3] & 0xf) << 12) |
   ((data[8 * i + 4] & 0xf) << 16) |
   ((data[8 * i + 5] & 0xf) << 20) |
   ((data[8 * i + 6] & 0xf) << 24);
   system_hw_write_32(data_addr, hw_data);
}

static void read_lut3d_ram_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = system_hw_read_32(data_addr);
        data[i + 1] = hw_data & 0xffff;
        data[i + 2] = (hw_data >> 8) & 0xffff;
        hw_data = system_hw_read_32(data_addr);
        data[i] = (hw_data) & 0xffff;
    }
}

static void write_lut3d_ram_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = (data[i + 2] & 0xffff) |
                  ((data[i + 1] & 0xff) << 16);
        system_hw_write_32(data_addr, hw_data);

        hw_data = ((data[i] & 0xff) << 16);
        system_hw_write_32(data_addr, hw_data);
    }
}

static void read_lc_map_ram_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = system_hw_read_32(data_addr);
        data[i] = hw_data & 0x3ff;
        data[i + 1] = (hw_data >> 10) & 0x3ff;
        data[i + 2] = (hw_data >> 20) & 0x3ff;
        hw_data = system_hw_read_32(data_addr);
        data[i + 3] = hw_data & 0x3ff;
        data[i + 4] = (hw_data >> 10) & 0x3ff;
        data[i + 5] = (hw_data >> 20) & 0x3ff;
    }
}

static void write_lc_map_ram_lut(u32 addr, u32 data_addr, u32 *data, u32 len)
{
    u32 i, j, hw_data;

    system_hw_write_32(addr, 0);
    for (i = 0; i < len; i++) {
        hw_data = (data[i + 2] & 0xffff) |
                  ((data[i + 1] & 0xff) << 16);
        system_hw_write_32(data_addr, hw_data);

        hw_data = ((data[i] & 0xff) << 16);
        system_hw_write_32(data_addr, hw_data);
    }
}

static struct lut_list lut_table[] = {
    {0x0299 << 2, 0x029a << 2,   289,   289, read_lblc_lut, write_lblc_lut},  //lblc_0
    {0x029b << 2, 0x029b << 2,   289,   289, read_lblc_lut, write_lblc_lut},  //lblc_1
    {0x0330 << 2, 0x0331 << 2,   256,   256, read_normal32_lut, write_normal32_lut},//dpc_spc
    {0x071a << 2, 0x071b << 2,    33,   33, read_normal32_lut, write_normal32_lut}, //fed_sqrt0
    {0x071c << 2, 0x071d << 2,   129,  129, read_normal32_lut, write_normal32_lut}, //fed_sqrt1
    {0x0af6 << 2, 0x0af7 << 2,   129,   129, read_normal32_lut, write_normal32_lut}, //lns_eotf1

    {0x0af0 << 2, 0x0af1 << 2,   49,  49, read_lns_rad_lut, write_lns_rad_lut},//lns_rad_lut49
    {0x0af2 << 2, 0x0af3 << 2, 3072, 3072, read_lns_mesh_lut, write_lns_mesh_lut},  //lns_mesh
    {0x0b10 << 2, 0x0b11 << 2,   129,   129, read_gtm_lut, write_gtm_lut},//gtm_lut129
    {0x1382 << 2, 0x1383 << 2,   33,   33, read_ae_stat_blk_wet_lut, write_ae_stat_blk_wet_lut}, //ae_blk
    {0x1480 << 2, 0x1481 << 2,   48,   48, read_ae_stat_blk_wet_lut, write_ae_stat_blk_wet_lut}, //awb_blk
    {0x1122 << 2, 0x1123 << 2,   129,   129, read_gtm_lut, write_gtm_lut}, //pst_gamma
    {0x1128 << 2, 0x1129 << 2,   729,   729, read_lut3d_ram_lut, write_lut3d_ram_lut},
    {0x18f3 << 2, 0x18f4 << 2,   96,   96, read_lc_map_ram_lut, write_lc_map_ram_lut},
};

int aisp_get_lut_id(u32 addr)
{
    int ret = 0;
    u32 i;
    for (i = 0; i < NELEM(lut_table); i++) {
        if (lut_table[i].addr_addr == (addr & 0xffff)) {
            ret = i;
            break;
        }
    }

    if (i >= NELEM(lut_table))
        ret = -1;

    return ret;
}

void aisp_read_lut(u32 addr, u32 *buf, u32 size)
{
    int idx;

    idx = aisp_get_lut_id(addr);
    if (idx < 0) {
        pr_err("wrong lut addr 0x%x\n", addr / 4);
        return;
    }

    if (lut_table[idx].lut_len != size) {
        pr_err("wrong lut size %d\n", size);
        return;
    }

    if (lut_table[idx].read_lut)
        lut_table[idx].read_lut(addr, lut_table[idx].data_addr, buf, size);

}
void aisp_write_lut(u32 addr, u32 *buf, u32 size)
{
    int idx;

    idx = aisp_get_lut_id(addr);
    if (idx < 0) {
        pr_err("wrong lut addr 0x%x\n", addr / 4);
        return;
    }

    if (lut_table[idx].lut_len != size) {
        pr_err("wrong lut size %d\n", size);
        return;
    }

    if (lut_table[idx].write_lut)
        lut_table[idx].write_lut(addr, lut_table[idx].data_addr, buf, size);
}

