// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/init.h>
#include <linux/version.h>
#include <linux/types.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/amlogic/media/vout/panel_utils/aml_model.h>
#ifdef CONFIG_AMLOGIC_LCD_TCON
#include <linux/amlogic/media/vout/lcd/lcd_tcon_data.h>
#endif
#include "connectors/lcd_connector.h"
#include "lcd_common.h"

#define INTE_BIN_PATH_LEN             256

static struct {
	unsigned short type;
	char *name;
} inte_json_name_arr[] = {
	{ LCD_TCON_DATA_BLOCK_TYPE_MAX,          "unknown" },
	{ LCD_TCON_DATA_BLOCK_TYPE_EXT_JSON,     "extern" },
	{ LCD_TCON_DATA_BLOCK_TYPE_CFG_JSON,     "basic&intf" },
	{ LCD_TCON_DATA_BLOCK_TYPE_TIMING_JSON,  "timing" },
	{ LCD_TCON_DATA_BLOCK_TYPE_PWR_SEQ_JSON, "pwr_seq" },
	{ LCD_TCON_DATA_BLOCK_TYPE_PHY_JSON,     "phy" },
	{ LCD_TCON_DATA_BLOCK_TYPE_BL_JSON,      "backlight" },
	{ LCD_TCON_DATA_BLOCK_TYPE_MISC_JSON,    "other_misc" },
};

static struct lcd_inte_mem_info_s inte_info = {
	.buf_loaded = 0,
	.en = 0,
};

struct lcd_inte_blk_mem_info_s *lcd_inte_get_block_by_type(unsigned short type)
{
	struct lcd_inte_mem_info_s *inte = lcd_inte_get();
	int i = 0;

	if (!inte || !inte->blk_tbl)
		return NULL;

	for (i = 0; i < inte->block_cnt; i++) {
		if (type == inte->blk_tbl[i].type)
			return &inte->blk_tbl[i];
	}

	return NULL;
}

static const char *inte_json_get_val(struct json_parse_s *jsp,
		const char *sec_name, const char *item_name, const char *def_val)
{
	struct json_s *parent;
	const char *str;

	parent = json_get_object_child(jsp, jsp->root, sec_name);
	if (!parent)
		return def_val;

	str = json_get_obj_str(jsp, parent, item_name, NULL);
	if (!str)
		return def_val;

	return str;
}

static int lcd_inte_parse_json(struct aml_lcd_drv_s *pdrv)
{
	struct json_parse_s *jsp;
	const char *dir_uboot, *dir_kernel, *str;
	char u_path[INTE_BIN_PATH_LEN], k_path[INTE_BIN_PATH_LEN];

	jsp = get_panel_jsp(pdrv->index);
	if (!json_parse_ok(jsp)) {
		LCDPR("%s: lcd%d json not ready\n", __func__, pdrv->index);
		return -1;
	}

	dir_uboot = inte_json_get_val(jsp, "integrated_file", "panel_dir_uboot", NULL);
	if (!dir_uboot) {
		LCDERR("%s: no panel_dir_uboot\n", __func__);
		return -1;
	}

	dir_kernel = inte_json_get_val(jsp, "integrated_file", "panel_dir_kernel", NULL);
	if (!dir_kernel) {
		LCDERR("%s: no panel_dir_kernel\n", __func__);
		return -1;
	}

	str = inte_json_get_val(jsp, "integrated_file", "file_bin_path", NULL);
	if (!str) {
		LCDERR("%s: no file_bin_path\n", __func__);
		return -1;
	}

	if (path_name_compose(dir_uboot, str, u_path)) {
		LCDERR("%s: integrated uboot path is wrong\n", __func__);
		return -1;
	}

	//get kernel bin path
	if (path_name_compose(dir_kernel, str, k_path)) {
		LCDERR("%s: integrated kernel path is wrong\n", __func__);
		return -1;
	}

	inte_info.k_path = kzalloc(INTE_BIN_PATH_LEN, GFP_KERNEL);
	if (inte_info.k_path)
		strncpy(inte_info.k_path, k_path, INTE_BIN_PATH_LEN);
	else
		LCDERR("Alloc kernel path fail\n");

	return 0;
}

static struct json_parse_s *inte_block_get_jsp(struct lcd_inte_blk_mem_info_s *blk)
{
	struct lcd_inte_block_header_s *header;
	int size, ofs;

	if (!blk || !blk->data_vaddr)
		return NULL;

	header = (struct lcd_inte_block_header_s *)blk->data_vaddr;
	ofs = header->header_size + header->ext_header_size;
	size = header->block_size - ofs;
	return lcd_panel_json_parse_buffer(blk->data_vaddr + ofs, size);
}

static char *inte_get_name_by_type(unsigned short inte_type)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(inte_json_name_arr); i++) {
		if (inte_json_name_arr[i].type == inte_type)
			return inte_json_name_arr[i].name;
	}

	return inte_json_name_arr[0].name;
}

struct json_parse_s *lcd_inte_get_jsp_by_type(struct json_parse_s *jsp_dft,
		unsigned short inte_type)
{
	struct json_parse_s *jsp = jsp_dft;
	struct lcd_inte_blk_mem_info_s *blk;

	if (!lcd_inte_is_valid())
		goto __get_jsp_type_exit;

	blk = lcd_inte_get_block_by_type(inte_type);
	jsp = inte_block_get_jsp(blk);
	if (!jsp)
		jsp = jsp_dft;

__get_jsp_type_exit:
	if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL) {
		LCDPR("%s: get jsp(%s, %#x) from %s\n", __func__,
			inte_get_name_by_type(inte_type), inte_type,
			jsp == jsp_dft ? "default" : "integration");
	}
	return jsp;
}

static const char *inte_ini_get_val(void *inip,
		const char *sec_name, const char *item_name, const char *def_val)
{
	void *psec;
	const char *str;

	psec = lcd_ini_get_section(inip, sec_name);
	if (!psec)
		return def_val;

	str = lcd_ini_get_str(inip, psec, item_name, NULL);
	if (!str)
		return def_val;

	return str;
}

static int lcd_inte_parse_ini(struct aml_lcd_drv_s *pdrv)
{
	const char *str;
	void *inip;

	inip = get_panel_file_parse_mem(pdrv->index);
	if (!inip) {
		LCDERR("%s: parse_mem not ready\n", __func__);
		return -1;
	}

	str = inte_ini_get_val(inip, "integrated_Path", "FILE_BIN_PATH", NULL);
	if (!str) {
		LCDPR("%s: no FILE_BIN_PATH\n", __func__);
		return -1;
	}

	//get kernel bin path
	str = inte_ini_get_val(inip, "integrated_Path", "FILE_BIN_PATH_K", NULL);
	if (!str) {
		LCDERR("%s: no FILE_BIN_PATH_K\n", __func__);
		return -1;
	}

	inte_info.k_path = kzalloc(INTE_BIN_PATH_LEN, GFP_KERNEL);
	if (inte_info.k_path)
		strncpy(inte_info.k_path, str, INTE_BIN_PATH_LEN);
	else
		LCDERR("Alloc kernel path fail\n");
	return 0;
}

#ifdef CONFIG_AMLOGIC_LCD_TCON
static void lcd_inte_get_tcon_cnt(struct aml_lcd_drv_s *pdrv,
		struct lcd_inte_mem_info_s *inte)
{
	struct lcd_inte_blk_mem_info_s *blk = NULL;
	struct lcd_tcon_data_block_header_s *header;
	int i;

	if (!pdrv || !inte)
		return;

	inte->tcon_data_cnt = 0;
	inte->tcon_multi_cnt = 0;
	for (i = 0; i < inte->block_cnt; i++) {
		blk = &inte->blk_tbl[i];
		if (!blk->data_vaddr)
			continue;
		header = (struct lcd_tcon_data_block_header_s *)blk->data_vaddr;
		switch (blk->type) {
		case LCD_TCON_DATA_BLOCK_TYPE_BASIC_INIT:
			if (is_block_ctrl_ufr(header->block_ctrl))
				inte->tcon_data_cnt++;
			break;
		case LCD_TCON_DATA_BLOCK_TYPE_DEMURA_SET:
		case LCD_TCON_DATA_BLOCK_TYPE_DEMURA_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_ACC_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_DITHER_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_OD_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_LOD_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_VRR_LUT:
		case LCD_TCON_DATA_BLOCK_TYPE_VAC:
		case LCD_TCON_DATA_BLOCK_TYPE_PDF:
			inte->tcon_data_cnt++;
			if (is_block_ctrl_multi(header->block_ctrl))
				inte->tcon_multi_cnt++;
			break;
		default:
			break;
		}
	}
}
#endif

static int lcd_inte_parse_buffer(struct aml_lcd_drv_s *pdrv)
{
	struct lcd_inte_block_header_s *header = NULL;
	struct lcd_inte_ext_header_s ext_header = {0};
	struct lcd_inte_block_info_s *blk;
	unsigned char *buf = NULL;
	unsigned int size = 0, offset = 0;
	int ret = -1, i, valid = 1;

	if (!pdrv)
		goto __inte_parse_buffer_exit;

	if (!inte_info.buf || inte_info.buf_size <= 0)
		goto __inte_parse_buffer_exit;

	buf = inte_info.buf;
	memset(&ext_header, 0, sizeof(ext_header));
	header = (struct lcd_inte_block_header_s *)inte_info.buf;
	if (header->block_type != LCD_TCON_DATA_BLOCK_TYPE_INTE) {
		LCDERR("%s: integrate invalid type=%#x\n",
			__func__, header->block_type);
		goto __inte_parse_buffer_exit;
	}
	if (header->ext_header_size <= 0) {
		LCDERR("%s: invalid ext header\n", __func__);
		goto __inte_parse_buffer_exit;
	}
	memcpy(&ext_header, buf + header->header_size, 16);
	if (ext_header.block_cnt <= 0) {
		LCDERR("%s: invalid block cnt=%d\n",
			__func__, ext_header.block_cnt);
		goto __inte_parse_buffer_exit;
	}
	ext_header.block_tbl = kzalloc(ext_header.block_cnt *
		sizeof(struct lcd_inte_block_info_s), GFP_KERNEL);
	if (!ext_header.block_tbl) {
		LCDERR("%s: alloc ext block table fail\n", __func__);
		goto __inte_parse_buffer_exit;
	}
	memcpy(ext_header.block_tbl, buf + LCD_INTE_EXT_BLK_PRE_OFFSET,
		ext_header.block_cnt * sizeof(struct lcd_inte_block_info_s));

	//check valid
	offset = ext_header.block_tbl[0].offset;
	for (i = 0; i < ext_header.block_cnt; i++) {
		blk = &ext_header.block_tbl[i];
		if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL) {
			LCDPR("%s: blk[%d]: type=%#x, ofs=%#x, len=%#x(%d)\n",
				__func__, i, blk->type, blk->offset, blk->len, blk->len);
		}
		if (blk->offset < offset) {
			LCDERR("%s: blk[%d].ofs=%#x < prev.ofs_end=%#x\n",
				__func__, i, blk->offset, offset);
			valid = 0;
		}
		offset = blk->offset + blk->len;
		size += blk->len;
	}
	if (offset > header->block_size) {
		LCDERR("%s: last block end offset(0x%08x) > bin_size(0x%08x)\n",
			__func__, offset, header->block_size);
		valid = 0;
	}
	if (!valid)
		goto __inte_parse_buffer_exit;

	//fill integrated info
	inte_info.block_cnt = ext_header.block_cnt;
	inte_info.blk_tbl = kcalloc(ext_header.block_cnt,
		sizeof(struct lcd_inte_blk_mem_info_s), GFP_KERNEL);
	if (!inte_info.blk_tbl) {
		LCDERR("%s; alloc block table fail\n", __func__);
		goto __inte_parse_buffer_exit;
	}
	for (i = 0; i < ext_header.block_cnt; i++) {
		blk = &ext_header.block_tbl[i];
		inte_info.blk_tbl[i].type = blk->type;
		inte_info.blk_tbl[i].data_size = blk->len;
		inte_info.blk_tbl[i].data_vaddr = buf + blk->offset;
	}

#ifdef CONFIG_AMLOGIC_LCD_TCON
	lcd_inte_get_tcon_cnt(pdrv, &inte_info);
#endif

	//check user string info at the end of bin block
	i = ext_header.block_cnt - 1;
	offset = ext_header.block_tbl[i].offset + ext_header.block_tbl[i].len;
	if (offset < header->block_size) {
		size = header->block_size - offset + 1;
		inte_info.user_info = kzalloc(size, GFP_KERNEL);
		if (!inte_info.user_info) {
			LCDERR("%s: alloc user info fail\n", __func__);
			goto __inte_parse_buffer_exit;
		}
		strncpy(inte_info.user_info, buf + offset, size);
	}
	inte_info.en = 1;

	ret = 0;
__inte_parse_buffer_exit:
	if (ret) {
		kfree(inte_info.blk_tbl);
		kfree(inte_info.user_info);
		inte_info.blk_tbl = NULL;
		inte_info.user_info = NULL;
	}
	kfree(ext_header.block_tbl);
	return ret;
}

struct lcd_inte_mem_info_s *lcd_inte_get(void)
{
	return &inte_info;
}

int lcd_inte_is_valid(void)
{
	return inte_info.en;
}

static int inte_check_crc(unsigned char *buf, unsigned int size)
{
	struct lcd_inte_block_header_s *header;
	unsigned int raw_crc, cal_crc;

	if (!buf || size <= 0) {
		LCDERR("%s: invalid buffer\n", __func__);
		return -1;
	}

	header = (struct lcd_inte_block_header_s *)buf;
	raw_crc = *(unsigned int *)buf;
	cal_crc = cal_crc32(0, buf + 4, header->block_size - 4);
	if (raw_crc != cal_crc) {
		LCDERR("lcd_inte: crc fail, raw_crc=0x%08x, cal_crc=0x%08x\n",
			raw_crc, cal_crc);
		return -1;
	}

	return 0;
}

long lcd_inte_ioctl_handler(struct aml_lcd_drv_s *pdrv,
		int mcd_nr, unsigned long arg)
{
	struct aml_lcd_tcon_bin_s inte_buff;
	unsigned char *buf = NULL;
	void __user *argp;
	int ret = -EFAULT;

	if (!pdrv)
		goto __inte_ioctl_exit;

	argp = (void __user *)arg;
	if (IS_ERR_OR_NULL(argp))
		goto __inte_ioctl_exit;

	if (inte_info.buf_loaded && inte_info.en) {
		if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL)
			LCDPR("inte already loaded, skip\n");
		ret = 0;
		goto __inte_ioctl_exit;
	}

	switch (mcd_nr) {
	case LCD_IOC_GET_INTE_BIN_PATH_INFO:
		if (!inte_info.k_path)
			goto __inte_ioctl_exit;

		if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL)
			LCDPR("tcon: get inte k_path: %s\n", inte_info.k_path);
		if (copy_to_user(argp, inte_info.k_path, INTE_BIN_PATH_LEN)) {
			LCDERR("%s: copy to user fail\n", __func__);
			goto __inte_ioctl_exit;
		}
		break;
	case LCD_IOC_SET_INTE_BIN_DATA_INFO:
		memset(&inte_buff, 0, sizeof(struct aml_lcd_tcon_bin_s));
		if (copy_from_user(&inte_buff, argp,
				sizeof(struct aml_lcd_tcon_bin_s))) {
			goto __inte_ioctl_exit;
		}
		if (inte_buff.size <= 0) {
			LCDERR("%s: invalid data size %d\n",
				__func__, inte_buff.size);
			goto __inte_ioctl_exit;
		}
		buf = kzalloc(inte_buff.size, GFP_KERNEL);
		if (!buf) {
			LCDERR("%s: alloc buffer fail in size=%d\n",
				__func__, inte_buff.size);
			goto __inte_ioctl_exit;
		}

		argp = (void __user *)inte_buff.ptr;
		if (IS_ERR_OR_NULL(argp))
			goto __inte_ioctl_exit;

		if (copy_from_user(buf, argp, inte_buff.size))
			goto __inte_ioctl_exit;

		if (inte_check_crc(buf, inte_buff.size))
			goto __inte_ioctl_exit;

		inte_info.buf_size = inte_buff.size;
		inte_info.buf = buf;

		if (lcd_inte_parse_buffer(pdrv) < 0) {
			inte_info.buf_size = 0;
			inte_info.buf = NULL;
			goto __inte_ioctl_exit;
		}

		//update multi tcon and pq
#ifdef CONFIG_AMLOGIC_LCD_TCON
		if (lcd_tcon_load_from_inte(pdrv) < 0) {
			LCDERR("%s: tcon load from inte fail\n", __func__);
			goto __inte_ioctl_exit;
		}
#endif

		//TODO: update pmu
#ifdef CONFIG_AMLOGIC_LCD_EXTERN
//		lcd_extern_load_from_inte(pdrv);
#endif
		break;
	default:
		break;
	}

	ret = 0;

__inte_ioctl_exit:
	if (ret)
		kfree(buf);
	return ret;
}

void lcd_inte_info_print(struct aml_lcd_drv_s *pdrv, char *buf, int offset)
{
	struct lcd_inte_mem_info_s *inte = lcd_inte_get();
	struct lcd_inte_blk_mem_info_s *blk = NULL;
	struct lcd_inte_block_header_s *header;
	int i = 0, len = 0, n;

	if (!pdrv || !inte)
		return;

	if (!lcd_inte_is_valid())
		return;

	n = lcd_debug_info_len(len + offset);

	len += snprintf(buf + len, n, "integrate info:\n");
	len += snprintf(buf + len, n, "bin  path: size=%#x, %s\n",
		inte->buf_size, inte->k_path);
	len += snprintf(buf + len, n, "block cnt: %d\n", inte->block_cnt);
	for (i = 0; i < inte->block_cnt; i++) {
		blk = &inte->blk_tbl[i];
		header = (struct lcd_inte_block_header_s *)blk->data_vaddr;
		len += snprintf(buf + len, n,
			"block[%d]: type=%#x, size=%d, addr=0x%p, name=%s\n",
			i, blk->type, blk->data_size, blk->data_vaddr, header->name);
	}
	snprintf(buf + len, n, "user info: %s\n\n", inte->user_info);
}

int lcd_inte_pre_proc(void)
{
	struct lcd_inte_block_header_s *header;
	unsigned int size;
	unsigned char *mem;

	mem = lcd_transmit_mem_get(INTE_RESV_MEM_NAME, &size);
	if (!mem)
		return -1;

	header = (struct lcd_inte_block_header_s *)mem;
	if (header->block_size > size) {
		LCDERR("lcd_inte: size error, size=%d, block_size=%d\n",
			size, header->block_size);
		return -1;
	}

	if (inte_check_crc(mem, size) < 0)
		return -1;

	inte_info.buf = mem;
	inte_info.buf_size = header->block_size;
	inte_info.buf_loaded = 1;

	if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL)
		LCDPR("inte load from pre proc\n");

	return 0;
}

int lcd_inte_probe(struct aml_lcd_drv_s *pdrv)
{
	unsigned char file_type = PANEL_FILE_INVALID;
	int ret = -1;

	if (!pdrv)
		return -1;

	if (inte_info.en)
		return 0;

	if (inte_info.buf_loaded) {
		ret = lcd_inte_parse_buffer(pdrv);
		if (ret < 0) {
			lcd_transmit_mem_release(INTE_RESV_MEM_NAME);
			inte_info.buf_size = 0;
			inte_info.buf = NULL;
			goto __inte_probe_exit;
		}
	} else {
		memset(&inte_info, 0, sizeof(inte_info));

		if (pdrv->config_load == LCD_CONFIG_FILE) {
			file_type = get_panel_file_type(pdrv->index);
			if (file_type == PANEL_FILE_JSON)
				ret = lcd_inte_parse_json(pdrv);
			else if (file_type == PANEL_FILE_INI)
				ret = lcd_inte_parse_ini(pdrv);
			if (ret)
				goto __inte_probe_exit;
		} else {
			goto __inte_probe_exit;
		}
	}

	if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL) {
		LCDPR("%s: inte ready. file[%s], size=%d\n", __func__,
			inte_info.k_path, inte_info.buf_size);
	}

	ret = 0;
__inte_probe_exit:
	return ret;
}

void lcd_inte_remove(void)
{
	if (inte_info.buf_loaded)
		lcd_transmit_mem_release(INTE_RESV_MEM_NAME);
	else
		kfree(inte_info.buf);
	kfree(inte_info.k_path);
	kfree(inte_info.blk_tbl);
	kfree(inte_info.user_info);
	memset(&inte_info, 0, sizeof(inte_info));
}

