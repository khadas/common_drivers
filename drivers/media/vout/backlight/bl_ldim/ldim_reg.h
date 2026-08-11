/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#include "../../lcd_reg.h"
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/amlogic/media/vout/backlight/aml_ldim.h>
#ifndef _AML_LDIM_REG_H_
#define _AML_LDIM_REG_H_

#ifndef CONFIG_AMLOGIC_MEDIA_RDMA
#define LDIM_VSYNC_RDMA      0
#else
#define LDIM_VSYNC_RDMA      0
#endif

u32 VSYNC_RD_TABLE_REG(int tbl_idx, u32 adr);
int VSYNC_WR_TABLE_REG(int tbl_idx, u32 adr, u32 val);
int VSYNC_WR_TABLE_REG_BITS(int tbl_idx, u32 adr, u32 val, u32 start, u32 len);

void ldim_rdma_isr_process(void *arg);
int ldim_rdma_init(struct aml_ldim_driver_s *ldim_drv);
unsigned int  ldim_rdma_rd(unsigned int addr);
unsigned int  ldim_rdma_wr_bits(unsigned int addr, unsigned int val,
				    unsigned int start, unsigned int len);

void ldim_wr_vcbus(unsigned int addr, unsigned int val);
unsigned int ldim_rd_vcbus(unsigned int addr);
void ldim_wr_vcbus_bits(unsigned int addr, unsigned int val,
			unsigned int start, unsigned int len);
unsigned int ldim_rd_vcbus_bits(unsigned int addr,
				unsigned int start, unsigned int len);
void ldim_wr_reg_bits(unsigned int addr, unsigned int val,
				    unsigned int start, unsigned int len);
void ldim_wr_reg(unsigned int addr, unsigned int val);
unsigned int ldim_rd_reg(unsigned int addr);

#endif
