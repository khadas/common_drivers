// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/types.h>
#include <linux/amlogic/media/rdma/rdma_mgr.h>
#include "ldim_reg.h"
#include "../bl_regs.h"
#include "ldim_drv.h"

/* rdma register */
int ldim_rdma_handle;
int ldim_rdma_flag;
#define LDIM_FLAG_RDMA_DONE 0x00000001
#define RDMA_TABLE_SIZE (8 * (PAGE_SIZE))

void ldim_rdma_isr_process(void *arg)
{
	int ret;

	if (ldim_rdma_flag & LDIM_FLAG_RDMA_DONE) {
		ret = rdma_config(ldim_rdma_handle, RDMA_TRIGGER_VSYNC_INPUT);

		if (ret == 0)
			ldim_rdma_flag |= LDIM_FLAG_RDMA_DONE;
		else
			ldim_rdma_flag &= ~LDIM_FLAG_RDMA_DONE;
	}
}

void ldim_rdma_cb_process(void *arg)
{
	int ret;

	ret = rdma_config(ldim_rdma_handle, RDMA_TRIGGER_VSYNC_INPUT);

	if (ret == 0)
		ldim_rdma_flag |= LDIM_FLAG_RDMA_DONE;
	else
		ldim_rdma_flag &= ~LDIM_FLAG_RDMA_DONE;
}

static struct rdma_op_s rdma_op = {.irq_cb = ldim_rdma_cb_process,};

int ldim_rdma_init(struct aml_ldim_driver_s *ldim_drv)
{
	if (!ldim_drv)
		return -1;
	ldim_rdma_handle = rdma_register(&rdma_op, NULL, RDMA_TABLE_SIZE);
	if (ldim_rdma_handle < 0) {
		LDIMPR("rdma register fail (%d)\n", ldim_rdma_handle);
		return -1;
	}

	LDIMPR("ldim rdma channel:%d\n", ldim_rdma_handle);
	return 0;
}

unsigned int ldim_rdma_wr_bits(unsigned int addr, unsigned int val,
				    unsigned int start, unsigned int len)
{
	return rdma_write_reg_bits(ldim_rdma_handle, addr, val, start, len);
}

void ldim_rdma_wr(unsigned int addr, unsigned int val)
{
	rdma_write_reg(ldim_rdma_handle, addr, val);
}

unsigned int ldim_rdma_rd(unsigned int addr)
{
	return rdma_read_reg(ldim_rdma_handle, addr);
}

/*================================================================================================*/

void ldim_wr_vcbus(unsigned int addr, unsigned int val)
{
	bl_vcbus_write(addr, val);
}
EXPORT_SYMBOL(ldim_wr_vcbus);

unsigned int ldim_rd_vcbus(unsigned int addr)
{
	return bl_vcbus_read(addr);
}
EXPORT_SYMBOL(ldim_rd_vcbus);

void ldim_wr_vcbus_bits(unsigned int addr, unsigned int val,
			unsigned int start, unsigned int len)
{
	bl_vcbus_setb(addr, val, start, len);
}
EXPORT_SYMBOL(ldim_wr_vcbus_bits);

unsigned int ldim_rd_vcbus_bits(unsigned int addr,
				unsigned int start, unsigned int len)
{
	return bl_vcbus_getb(addr, start, len);
}
EXPORT_SYMBOL(ldim_rd_vcbus_bits);

//below for rdma write/read
void ldim_wr_reg_bits(unsigned int addr, unsigned int val,
				    unsigned int start, unsigned int len)
{
	unsigned int data;

	if (ldim_rdma_handle > 0) {
		ldim_rdma_wr_bits(addr, val, start, len);
	} else {
		data = VSYNC_RD_TABLE_REG(VIDEO_PARTITION_TABLE, addr);
		data = (data & (~(((1 << len) - 1) << start))) |
			((val & ((1 << len) - 1)) << start);
		VSYNC_WR_TABLE_REG(VIDEO_PARTITION_TABLE, addr, data);
	}
}
EXPORT_SYMBOL(ldim_wr_reg_bits);

void ldim_wr_reg(unsigned int addr, unsigned int val)
{
	if (ldim_rdma_handle > 0)
		ldim_rdma_wr(addr, val);
	else
		VSYNC_WR_TABLE_REG(VIDEO_PARTITION_TABLE, addr, val);
}
EXPORT_SYMBOL(ldim_wr_reg);

unsigned int ldim_rd_reg(unsigned int addr)
{
	if (ldim_rdma_handle > 0)
		return ldim_rdma_rd(addr);
	else
		return VSYNC_RD_TABLE_REG(VIDEO_PARTITION_TABLE, addr);
}
EXPORT_SYMBOL(ldim_rd_reg);
