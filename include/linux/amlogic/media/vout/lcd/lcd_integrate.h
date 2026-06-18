/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _LCD_INTEGRATE_H_
#define _LCD_INTEGRATE_H_

#include <linux/amlogic/media/vout/lcd/lcd_vout.h>
#include <linux/amlogic/media/vout/lcd/lcd_tcon_data.h>
#include <linux/amlogic/media/vout/panel_utils/json_parse.h>

#define INTE_RESV_MEM_NAME            "lcd_integrate"

struct lcd_inte_block_header_s {
	unsigned int crc32;
	unsigned char reserved[4];
	unsigned int block_size;
	unsigned short header_size;
	unsigned short ext_header_size;
	unsigned short block_type;
	unsigned char reserved2[8];
	unsigned short chipid;
	unsigned char name[LCD_TCON_INIT_BIN_NAME_SIZE];
	char version[LCD_TCON_INIT_BIN_VERSION_SIZE];
};

struct lcd_inte_block_info_s {
	unsigned short type;  //LCD_TCON_DATA_BLOCK_TYPE_XXX
	unsigned char reserved[2];
	unsigned int offset;
	unsigned int len;
	unsigned char reserved2[4];
};

#define LCD_INTE_EXT_BLK_PRE_OFFSET (LCD_TCON_DATA_BLOCK_HEADER_SIZE + 16)  //offset of bin
struct lcd_inte_ext_header_s {
	unsigned char block_cnt;
	unsigned char reserved[15];
	struct lcd_inte_block_info_s *block_tbl;
};

struct lcd_extern_data_block_extheader_s {
	unsigned char ext_type;
	unsigned char addr[4];
	unsigned char reserved[3];
	unsigned int init_on_len;
	unsigned int init_off_len;
};

/////////////////////////////////////////////////////
struct lcd_inte_blk_mem_info_s {
	unsigned short type;  //LCD_TCON_DATA_BLOCK_TYPE_XXX
	unsigned int data_size;
	unsigned char *data_vaddr;
};

struct lcd_inte_mem_info_s {
	//readed buffer
	unsigned char buf_loaded;
	unsigned int buf_size;
	unsigned char *buf;
	unsigned char *k_path;  //kernel path

	/* follow need analyse */
	unsigned int en;  //integrated function enable/disable
	unsigned int block_cnt;
	int tcon_data_cnt;  //tcon pq & tcon multi counter inside blocks
	int tcon_multi_cnt;  //tcon pq multi counter inside blocks
	struct lcd_inte_blk_mem_info_s *blk_tbl;
	char *user_info;
};

int lcd_inte_pre_proc(void);
int lcd_inte_probe(struct aml_lcd_drv_s *pdrv);
struct lcd_inte_mem_info_s *lcd_inte_get(void);
int lcd_inte_is_valid(void);
long lcd_inte_ioctl_handler(struct aml_lcd_drv_s *pdrv,
		int mcd_nr, unsigned long arg);
void lcd_inte_info_print(struct aml_lcd_drv_s *pdrv, char *buf, int offset);
void lcd_inte_remove(void);

struct lcd_inte_blk_mem_info_s *lcd_inte_get_block_by_type(unsigned short type);
struct json_parse_s *lcd_inte_get_jsp_by_type(struct json_parse_s *jsp_dft,
		unsigned short inte_type);

#endif  //_LCD_INTEGRATE_H_

