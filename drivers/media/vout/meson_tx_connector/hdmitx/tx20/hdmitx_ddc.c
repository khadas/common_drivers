// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/mm.h>
#include <linux/major.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/cdev.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/rtc.h>
#include <linux/timekeeping.h>

#include "hdmitx_hw.h"
#include "hdmitx_reg.h"
#include "hdmitx_reg_ops.h"

const char *slave_msg[] = {
	[EDID_SLAVE] = "edid",
	[HDCP_SLAVE] = "hdcp",
	[SCDC_SLAVE] = "scdc",
};

const char *scdc_msg[] = {
	[SINK_VER] = "sink version",
	[SOURCE_VER] = "source version",
	[UPDATE_0] = "update0",
	[UPDATE_1] = "update1",
	[TMDS_CFG] = "tmds_config",
	[SCRAMBLER_ST] = "scrambler_status",
	[CONFIG_0] = "config_0",
	[STATUS_FLAGS_0] = "status_flags_0",
	[STATUS_FLAGS_1] = "status_flags_1",
	[ERR_DET_0_L] = "error detect ch0 L",
	[ERR_DET_0_H] = "error detect ch0 H",
	[ERR_DET_1_L] = "error detect ch1 L",
	[ERR_DET_1_H] = "error detect ch1 H",
	[ERR_DET_2_L] = "error detect ch2 L",
	[ERR_DET_2_H] = "error detect ch2 H",
	[ERR_DET_CHKSUM] = "error detect checksum",
	[TEST_CONFIG_0] = "test_config_0",
	[MANUFACT_IEEE_OUI_2] = "manufacturer ieee oui 2",
	[MANUFACT_IEEE_OUI_1] = "manufacturer ieee oui 1",
	[MANUFACT_IEEE_OUI_0] = "manufacturer ieee oui 0",
	[DEVICE_ID] = "device id",
	[MANUFACT_SPECIFIC] = "manufacturer specific",
};

static void pr_scdc_err_info(const char *func_name, u8 slave, u8 offset_addr,
	bool wr_flag, u8 *data)
{
	/* if operation is writing, then print data */
	if (wr_flag) {
		if (slave == SCDC_SLAVE) {
			HDMITX_ERROR("E: %s %s %s 0x%02x\n",
				func_name, slave_msg[SCDC_SLAVE],
				scdc_msg[offset_addr] ? scdc_msg[offset_addr] : "rsvd", *data);
		} else {
			if (slave_msg[slave])
				HDMITX_ERROR("E: %s %s 0x%02x 0x%02x 0x%02x\n",
					func_name, slave_msg[slave], slave, offset_addr, *data);
			else
				HDMITX_ERROR("E: %s unknown slave: <0x%x> 0x%02x 0x%02x\n",
					func_name, slave, offset_addr, *data);
		}
	} else {
		if (slave == SCDC_SLAVE) {
			HDMITX_ERROR("E: %s %s %s\n",
				func_name, slave_msg[SCDC_SLAVE],
				scdc_msg[offset_addr] ? scdc_msg[offset_addr] : "rsvd");
		} else {
			if (slave_msg[slave])
				HDMITX_WARNING("E: %s %s 0x%02x 0x%02x\n",
					func_name, slave_msg[slave], slave, offset_addr);
			else
				HDMITX_ERROR("E: %s unknown slave: <0x%x> 0x%02x\n",
					func_name, slave, offset_addr);
		}
	}
}

static uint32_t ddc_write_1byte(struct hdmitx_hw_common *hw_comm,
				u8 slave, u8 offset_addr, u8 data)
{
	u32 st = 0;

	mutex_lock(&hw_comm->ddc_mutex);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SLAVE, slave);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_ADDRESS, offset_addr);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_DATAO, data);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_OPERATION, 1 << 4);
	mdelay(2);
	if (hdmitx_rd_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0) & (1 << 0)) {
		st = 0;
		pr_scdc_err_info(__func__, slave, offset_addr, 1, &data);
	} else {
		st = 1;
	}
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0, 0x7);

	mutex_unlock(&hw_comm->ddc_mutex);
	return st;
}

static uint32_t ddc_read_8byte_nolock(struct hdmitx_hw_common *hw_comm,
				      u8 slave, u8 offset_addr, u8 *data)
{
	u32 st = 0;
	s32 i;

	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SLAVE, slave);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_ADDRESS, offset_addr);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_OPERATION, 1 << 2);
	mdelay(2);
	if (hdmitx_rd_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0) & (1 << 0)) {
		st = 0;
		pr_scdc_err_info(__func__, slave, offset_addr, 0, data);
	} else {
		st = 1;
	}
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0, 0x7);
	for (i = 0; i < 8; i++)
		data[i] = hdmitx_rd_reg(hw_comm, HDMITX_DWC_I2CM_READ_BUFF0 + i);

	return st;
}

static uint32_t ddc_read_8byte(struct hdmitx_hw_common *hw_comm,
			       u8 slave, u8 offset_addr, u8 *data)
{
	u32 st = 0;

	mutex_lock(&hw_comm->ddc_mutex);
	st = ddc_read_8byte_nolock(hw_comm, slave, offset_addr, data);
	mutex_unlock(&hw_comm->ddc_mutex);
	return st;
}

static u32 ddc_read_1byte_nolock(struct hdmitx_hw_common *hw_comm,
				 u8 slave, u8 offset_addr, u8 *data)
{
	u32 st = 0;

	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SLAVE, slave);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_ADDRESS, offset_addr);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_OPERATION, 1 << 0);
	mdelay(2);
	if (hdmitx_rd_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0) & (1 << 0)) {
		st = 0;
		pr_scdc_err_info(__func__, slave, offset_addr, 0, data);
	} else {
		st = 1;
	}
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0, 0x7);
	*data = hdmitx_rd_reg(hw_comm, HDMITX_DWC_I2CM_DATAI);

	return st;
}

u32 ddc_read_1byte(struct hdmitx_hw_common *hw_comm, u8 slave, uint8_t offset_addr,
	uint8_t *data)
{
	u32 st = 0;

	mutex_lock(&hw_comm->ddc_mutex);
	st = ddc_read_1byte_nolock(hw_comm, slave, offset_addr, data);
	mutex_unlock(&hw_comm->ddc_mutex);
	return st;
}

static uint32_t hdcp_rd_bksv(struct hdmitx_hw_common *hw_comm, u8 *data)
{
	return ddc_read_8byte(hw_comm, HDCP_SLAVE, HDCP14_BKSV, data);
}

void scdc_rd_sink(struct hdmitx_hw_common *hw_comm, u8 adr, u8 *val)
{
	ddc_read_1byte(hw_comm, SCDC_SLAVE, adr, val);
}

void scdc_wr_sink(struct hdmitx_hw_common *hw_comm, u8 adr, u8 val)
{
	ddc_write_1byte(hw_comm, SCDC_SLAVE, adr, val);
}

uint32_t hdcp_rd_hdcp14_ver(struct hdmitx_hw_common *hw_comm)
{
	int ret = 0;
	u8 bksv[8] = {0};

	ret = hdcp_rd_bksv(hw_comm, &bksv[0]);
	if (ret)
		return 1;
	ret = hdcp_rd_bksv(hw_comm, &bksv[0]);
	if (ret)
		return 1;

	return 0;
}

uint32_t hdcp_rd_hdcp22_ver(struct hdmitx_hw_common *hw_comm)
{
	u32 ret;
	u8 ver;

	ret = ddc_read_1byte(hw_comm, HDCP_SLAVE, HDCP2_VERSION, &ver);
	if (ret)
		return ver == 0x04;
	ret = ddc_read_1byte(hw_comm, HDCP_SLAVE, HDCP2_VERSION, &ver);
	if (ret)
		return ver == 0x04;

	return 0;
}

/* only for I2C reactive using */
void edid_read_head_8bytes(struct hdmitx_hw_common *hw_comm)
{
	u8 head[8] = {0};

	ddc_read_8byte(hw_comm, EDID_SLAVE, 0x00, head);
}

/*
 * Note: read 8 Bytes of EDID data every time
 */
#define EDID_WAIT_TIMEOUT	10
void hdmitx_read_edid(struct hdmitx_common *tx_comm, unsigned char *rx_edid)
{
	unsigned int timeout = 0;
	unsigned int timeout_cnt = 0;
	unsigned int i;
	unsigned int byte_num = 0;
	unsigned char blk_no = 1;
	struct hdmitx_hw_common *hw_comm = tx_comm->tx_hw;

	if (!rx_edid)
		return;
	mutex_lock(&hw_comm->ddc_mutex);
	/* Program SLAVE/ADDR */
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SLAVE, 0x50);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0, 1 << 1);
	/* Read complete EDID data sequentially */
	while (byte_num < EDID_BLK_SIZE * blk_no) {
		hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_ADDRESS,  byte_num & 0xff);
		hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SEGADDR, 0x30);
		hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_OPERATION, 1 << 3);
		/* Program SEGPTR */
		if (byte_num % (EDID_BLK_SIZE * 2) == 0)
			hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SEGPTR, byte_num >> 8);
		/* Wait until I2C done */
		timeout = 0;
		while (timeout < EDID_WAIT_TIMEOUT &&
		       !(hdmitx_rd_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0) & (1 << 1))) {
			mdelay(2);
			timeout++;
			timeout_cnt++;
		}
		if (timeout == EDID_WAIT_TIMEOUT)
			hdmitx_current_status(tx_comm, TX_EDID_I2C_ERROR);

		hdmitx_wr_reg(hw_comm, HDMITX_DWC_IH_I2CM_STAT0, 1 << 1);
		/* Read back 8 bytes */
		for (i = 0; i < 8; i++) {
			rx_edid[byte_num] =
				hdmitx_rd_reg(hw_comm, HDMITX_DWC_I2CM_READ_BUFF0 + i);
			if (byte_num == 126)
				blk_no = rx_edid[126] + 1;
			byte_num++;
		}
		if (byte_num == 136)
			if (rx_edid[128 + 4] == EXTENSION_EEODB_EXT_TAG &&
				rx_edid[128 + 5] == EXTENSION_EEODB_EXT_CODE)
				blk_no = rx_edid[128 + 6] + 1;
		if (blk_no > 8) {
			HDMITX_INFO("edid extension block number:");
			HDMITX_INFO(" %d, reset to MAX 7\n", blk_no - 1);
			blk_no = 8; /* Max extended block */
		}
	}
	if (timeout_cnt >= EDID_WAIT_TIMEOUT)
		HDMITX_INFO("ddc timeout = %d\n", timeout_cnt);
	/* Because DRM will use segment registers,
	 * so clear the registers to default
	 */
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SEGADDR, 0x0);
	hdmitx_wr_reg(hw_comm, HDMITX_DWC_I2CM_SEGPTR, 0x0);
	mutex_unlock(&hw_comm->ddc_mutex);
} /* hdmi20_tx_read_edid */

/* read rx_status 2bytes take 4.4ms each time, poll rx_status for 300ms */
static int poll_status_ms = 300;
void hdmitx_reset_tv_hdcp(struct hdmitx_hw_common *hw_comm)
{
	u8 data1, data2;
	int hdcpSize;
	__u64 timeout;

	HDMITX_INFO("[hdcp22] reset hdcp2.2 of special TV\n");
	mutex_lock(&hw_comm->ddc_mutex);
	timeout = get_jiffies_64() + msecs_to_jiffies(poll_status_ms);

	while (time_before64(get_jiffies_64(), timeout)) {
		/* HDMITX_INFO("[hdcp22] Reading RxStatus..."); */

		/* 2b-register, i2c controller can only do 1B or 8B reads */
		if (!ddc_read_1byte_nolock(hw_comm, HDCP_SLAVE, HDCP2_RXSTATUS, &data1))
			break;
		if (!ddc_read_1byte_nolock(hw_comm, HDCP_SLAVE, HDCP2_RXSTATUS + 1, &data2))
			break;
		/* HDMITX_INFO("[hdcp22] rx_status %02hhx:%02hhx\n", data1, data2); */
		hdcpSize = data1 | ((data2 & 3) << 8);
		if (hdcpSize) {
			pr_err("[hdcp22] forcely read 1 byte msg to reset and empty queue of RX\n");
			ddc_read_1byte_nolock(hw_comm, HDCP_SLAVE, HDCP2_RD_MSG, &data2);
		}
	}

	/* wait 100ms for HDCP22 TV controller restart work */
	msleep_interruptible(100);
	mutex_unlock(&hw_comm->ddc_mutex);
}

