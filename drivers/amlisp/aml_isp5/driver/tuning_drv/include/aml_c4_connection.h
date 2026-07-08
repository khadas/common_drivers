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
 * modification is strictly prohibited without prior written permission
 * from Amlogic.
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

#ifndef __AML_C4_CONNECTION_H__
#define __AML_C4_CONNECTION_H__

#include <linux/types.h>
#include <linux/io.h>

struct clk;
struct device;
struct task_struct;

#define ISP_REG_CORE_BASE       0xff540000 //0xff000000
#define ISP_REG_CORE_LEN        ((0x5d00 + 0x20 * 7) << 2)

#define ISP_REG_DISP_BASE       0xff566000 //0xfe047000
#define ISP_REG_DISP_LEN        (0x3f0 << 2)

#define MIPI_BASE_BASE          0xff558000 //0xff018000
#define MIPI_REG_LEN            (0x2c38 << 2)

#define BUS_ERROR_RESET -1
#define BUS_ERROR_FATAL -2
#define ISP_CONFIG_LUT_OFFSET    0x100000
#define ISP_CONFIG_PING_OFFSET    0x18E88
#define ISP_CONFIG_PING_SIZE    0x17FC0

void aisp_connection_init( void );
void aisp_connection_process( void );
void aisp_connection_destroy( void );
int connection_thread( void *foo );

struct isp_info_t {
	struct clk *csi_clk;
	struct clk *isp_clk;
	struct clk *dewarp_clk;
	struct device *dev;
	void __iomem *isp_base;
	void __iomem *disp_base;
	void __iomem *mipi_base;
};

uint32_t system_hw_read_32( u32 addr );

void system_hw_write_32( u32 addr, u32 data);

extern struct task_struct *isp_fw_connections_thread;
extern void __iomem *p_hw_base;
extern uint32_t camera_id;
extern struct isp_info_t dev_info[4];
extern int ctrl_queue_state;

#endif /* __AML_C4_CONNECTION_H__ */
