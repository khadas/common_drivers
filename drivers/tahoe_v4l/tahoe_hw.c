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

#include <linux/kernel.h>
#include <linux/sysfs.h>
#include <linux/firmware.h>

#include "tahoe_register.h"
#include "tahoe_hw.h"

#define  PRELOAD_SIZE  64

#define FORCE_IDR_TYPE   2

void disable_host_scrw_irq(struct tahoe_device *dev)
{
    tahoe_reg_write(dev, TAHOE_VRISC_IRQ_MASK,
      0 | //frme
      1 << 1 | //frms
      1 << 2 | //scrw
      1 << 3 | //rdma
      1 << 4); //prel
}

void enable_vrisc_scrw_irq(struct tahoe_device *dev)
{
    tahoe_reg_write(dev, TAHOE_VRISC_EIRQ_MASK,
      0 | //frme
      0 << 1 | //frms
      0 << 2 | //scrw
      0 << 3 | //rdma
      0 << 4); //prel
}



int tahoe_load_fw(struct tahoe_device *dev, const char *fw_name)
{
	const struct firmware *fw;
	int ret;

    enc_pr(LOG_ERROR, "tahoe_load_firmware %s\n",fw_name);
	ret = request_firmware(&fw, fw_name, dev->dev);
	if (ret) {
		enc_pr(LOG_ERROR, "request_firmware, fail: %d\n", ret);
		return ret;
	}
    enc_pr(LOG_ERROR,"request_firmware success,len:%zu,data:%lx\n",fw->size,(unsigned long)fw->data);

    enc_pr(LOG_ERROR,"dev->fw_buffer.virt_addr:%llx\n",dev->fw_buffer.virt_addr);
    memcpy((void*)dev->fw_buffer.virt_addr, fw->data, fw->size);

    enc_pr(LOG_ERROR,"tahoe_load_fw,%llx %px\n",dev->fw_buffer.virt_addr,(void*)dev->fw_buffer.virt_addr);
	return 0;
}



void create_channel(struct tahoe_device *dev,struct tahoe_inst *pinst)
{
    int data = 0;
    struct tahoe_param *param = &pinst->param;
    enc_pr(LOG_ERROR,"[%s][%d]create_channel start\n", __func__, __LINE__);
    disable_host_scrw_irq(dev);

    tahoe_reg_write(dev, CHN_ID, param->id);
    tahoe_reg_write(dev, ENC_FMT, param->codec_type);  // 0: h264; 1: h265;
    tahoe_reg_write(dev, MFDIN_INPUT_FMT, param->fmt); //input_fmt
    tahoe_reg_write(dev, ENC_PIC_W, param->width);
    tahoe_reg_write(dev, ENC_PIC_H, param->height);

    tahoe_reg_write(dev, MEM_POOL_ADDR_MSB, ((pinst->s_video_memory.phys_addr >> 32) & 0x03)); //addr bit num flag: tahoe:1, c4:0
    tahoe_reg_write(dev, MEM_POOL_ADDR_LSB, pinst->s_video_memory.phys_addr); //fw memory pool
    enc_pr(LOG_ERROR,"channel %d, fw addr begin:%lx,codec type:%d\n",param->id,(ulong)pinst->s_video_memory.phys_addr,param->codec_type);

    tahoe_reg_write(dev, ENC_BITRATE, param->bitrate); //need default value

    tahoe_reg_write(dev, ENC_FPS, param->fps);
    tahoe_reg_write(dev, ENC_GOP, param->gop);

    tahoe_reg_write(dev, ENC_PROFILE, param->profile);
    tahoe_reg_write(dev, ENC_LEVEL, (param->level & 0xff) << 0 | (param->tier & 0xff ) << 16);

    tahoe_reg_write(dev, ENC_RC_MODE, (param->rc_mode & 0xff) |
                                     (param->init_qp & 0xff) << 8 |
                                     (param->fix_qp_I & 0xff) << 16 |
                                     (param->fix_qp_P & 0xff) << 24);

    tahoe_reg_write(dev, MFDI_ROTATION_MODE, 0/*(handle->rotation_mode & 0x3) << 1 |
                                            (handle->mirror_mode & 0x3) << 3*/);

    tahoe_reg_write(dev, MFDI_CROP_START, 0/*(handle->crop_x & 0x3fff) << 0 |
                                        (handle->crop_y & 0x3fff) << 16*/);
    tahoe_reg_write(dev, ENC_PARA_CROP_WH, 0/*(handle->crop_w & 0x3fff) << 0 |
                                            (handle->crop_h & 0x3fff) << 16*/);

    tahoe_reg_write(dev, CRE_COLOR_ASPECT,(param->coloraspect_enable | (param->video_full_range_flag << 1) | (param->colour_primaries << 8) |
                                         (param->transfer_characteristics << 16) | (param->matrix_coefficients << 24)));

    tahoe_reg_write(dev, GOLDEN_MATCH_FLAG, param->golden_match_flag);

    enc_pr(LOG_ERROR,"create_channel profile:%d,level:%d,bitrate:%d,fps:%d,gop:%d\n",param->profile,param->level,param->bitrate,param->fps,param->gop);
    enable_vrisc_scrw_irq(dev);

    tahoe_reg_write(dev, CMD_OPT_CODE, CMD_CREATE_CHN);
    data = tahoe_reg_read(dev, CMD_OPT_CODE);
    while (CMD_DONE != data) {
        data = tahoe_reg_read(dev, CMD_OPT_CODE);
    }

    param->poc = 0;
    enc_pr(LOG_ERROR,"[%s][%d]create_channel end\n", __func__, __LINE__);
}



void encode_header(struct tahoe_device *dev, struct tahoe_inst *inst)
{
    int data = 0;

    disable_host_scrw_irq(dev);
    tahoe_reg_write(dev, CHN_ID, inst->param.id);

//for vps/sps/pps
    tahoe_reg_write(dev, HEADER_VPS_ADDR, inst->vps.phy_addr_alloc);
    tahoe_reg_write(dev, HEADER_SPS_ADDR, inst->sps.phy_addr_alloc);
    tahoe_reg_write(dev, HEADER_PPS_ADDR, inst->pps.phy_addr_alloc);
    tahoe_reg_write(dev, HEADER_ADDR_HIGHER, (((inst->sps.phy_addr_alloc >> 32) & 0x3) | \
                                            (((inst->pps.phy_addr_alloc >> 32) & 0x03) << 2) | \
                                            (((inst->vps.phy_addr_alloc >> 32) & 0x03) << 4)));
    enc_pr(LOG_INFO,"[%s][%d]handle->header_buff 0:0x%llx, 1:0x%llx, 2:0x%llx\n", \
        __func__,__LINE__,
        inst->vps.phy_addr_alloc, \
        inst->sps.phy_addr_alloc, \
        inst->pps.phy_addr_alloc);

    enable_vrisc_scrw_irq(dev);
    tahoe_reg_write(dev, CMD_OPT_CODE, CMD_GET_ENC_PARAMETERS);
    data = tahoe_reg_read(dev, CMD_OPT_CODE);

    while (CMD_DONE != data) {
        data = tahoe_reg_read(dev, CMD_OPT_CODE);
    }

    enc_pr(LOG_INFO,"encode header done\n");
}


void dynamic_parameter_set(struct tahoe_device *dev,struct tahoe_param *param)
{
    int data = 0;

    disable_host_scrw_irq(dev);
    tahoe_reg_write(dev,CHN_ID, param->id);
    tahoe_reg_write(dev,ENC_PARAM_FPS, param->fps);
    tahoe_reg_write(dev,ENC_PARAM_GOP, param->gop);
    tahoe_reg_write(dev,ENC_PARAM_BITRATE, param->bitrate);
    tahoe_reg_write(dev,ENC_PARAM_RC_MODE, (param->rc_mode & 0xff));
    enc_pr(LOG_INFO,"[%s][%d]param->fps:%d, param->gop:%d, param->bitrate:%d, param->rc_mode:%d\n",__func__,__LINE__,
        param->fps, param->gop, param->bitrate, param->rc_mode);
    enable_vrisc_scrw_irq(dev);
    tahoe_reg_write(dev,CMD_OPT_CODE, CMD_ENC_PARAMETER_SETS);
    data = tahoe_reg_read(dev, CMD_OPT_CODE);
    while (CMD_DONE != data) {
        data = tahoe_reg_read(dev, CMD_OPT_CODE);
    }
}


int get_header(struct tahoe_device *dev, struct tahoe_inst *inst)
{
    int headerLength = 0;//, vpsLength, spsLength, ppsLength;

    inst->vps.phy_addr_act = ((((uint64_t)(tahoe_reg_read(dev, HEADER_ADDR_HIGHER) >> 4) & 0x03)) << 32) | tahoe_reg_read(dev,HEADER_VPS_ADDR);
    inst->sps.phy_addr_act = (((uint64_t)(tahoe_reg_read(dev, HEADER_ADDR_HIGHER) & 0x03)) << 32) | tahoe_reg_read(dev,HEADER_SPS_ADDR);
    inst->pps.phy_addr_act = ((((uint64_t)(tahoe_reg_read(dev, HEADER_ADDR_HIGHER) >> 2) & 0x03)) << 32) | tahoe_reg_read(dev,HEADER_PPS_ADDR);

    headerLength = tahoe_reg_read(dev,HEADER_SIZE);
    enc_pr(LOG_INFO,"[%s][%d]vpsPhyAddr:0x%llx\n", __func__, __LINE__,inst->vps.phy_addr_act);
    enc_pr(LOG_INFO,"[%s][%d]spsPhyAddr:0x%llx\n", __func__, __LINE__,inst->sps.phy_addr_act);
    enc_pr(LOG_INFO,"[%s][%d]ppsPhyAddr:0x%llx\n", __func__, __LINE__,inst->pps.phy_addr_act);
    enc_pr(LOG_INFO,"[%s][%d]ppsPhyAddr:0x%x\n", __func__, __LINE__,headerLength);

//00 vps sps pps，各占一个字节，最高8位没有
    inst->vps.size = (headerLength & 0xff0000) >> 16;
    inst->sps.size = (headerLength & 0xff00) >> 8;
    inst->pps.size = (headerLength & 0xff);

    enc_pr(LOG_INFO,"[%s][%d]headerLength:%d %d %d\n", __func__, __LINE__,inst->vps.size,inst->sps.size,inst->pps.size);
    return 0;
}


void encode_one_frame(struct tahoe_device *dev,struct tahoe_inst *pinst)
{
    int data = 0;
    int slice_qp = 0;
    struct tahoe_param *param = &pinst->param;

    if (pinst->param.poc == 0) {
        encode_header(dev,pinst);
        get_header(dev,pinst);
    }

    if (param->cfg_update == 1) {
        dynamic_parameter_set(dev, param);
        param->cfg_update = 0;
    }

    tahoe_reg_write(dev, TAHOE_CFG,
            1 << 0 |        //prp_enable
            1 << 1 |        //imd_enable
            0 << 2 |        //me_enable
            0 << 3 |        //rdo_enable
            0 << 4 |        //lpf_enable
            1 << 5 |        //tctrl_enable
            1 << 6 |        //fbcd_enable
            0 << 7 );       //ec_enable
    disable_host_scrw_irq(dev);
    tahoe_reg_write(dev, CHN_ID, param->id);

    ds_config(dev);

    enc_pr(LOG_INFO,"[%s][%d]handle->mfdin_input_fmt %d\n", __func__,__LINE__, param->fmt);
    if ((param->fmt == MFDI_INPUT_FMT_NV12) ||
        (param->fmt == MFDI_INPUT_FMT_NV21)) {
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_0, /*handle->buf_stride*/param->stride);
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_1, /*handle->buf_stride*/param->stride);
    } else if (param->fmt == MFDI_INPUT_FMT_YUV420_PLANAR) {
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_0, /*handle->buf_stride*/param->stride);
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_1, /*handle->buf_stride*/param->stride / 2);
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_2, /*handle->buf_stride*/param->stride / 2);
    } else if (param->fmt == MFDI_INPUT_FMT_RGB888) {
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_0, /*handle->buf_stride*/param->stride * 3);
    } else if (param->fmt == MFDI_INPUT_FMT_RGBA8888) {
        tahoe_reg_write(dev, PRP_MFDI_STRIDE_0, /*handle->buf_stride*/param->stride * 4);
    }

    if (param->force_idr) {
        tahoe_reg_write(dev, ENC_PARA_FRAME_TYPE, FORCE_IDR_TYPE);
        param->force_idr = 0;
        enc_pr(LOG_INFO,"[%s][%d]encode_one_frame force idr %d \n", __func__, __LINE__, param->poc);
    }

    if (param->poc <= 1)
        tahoe_reg_write(dev, TAHOE_DQME_SEARCH_CFG, 0x840);
    else {
        if (param->codec_type == CODEC_ID_H264)
            tahoe_reg_write(dev, TAHOE_DQME_SEARCH_CFG, 0x9a840);
        else
            tahoe_reg_write(dev, TAHOE_DQME_SEARCH_CFG, 0x66840);
    }

    tahoe_reg_write(dev, TAHOE_VRISC_SCRATCH_29, param->inpt_buf_addr[0]);//传yuv的地址；
    tahoe_reg_write(dev, TAHOE_VRISC_SCRATCH_30, param->inpt_buf_addr[1]);
    tahoe_reg_write(dev, TAHOE_VRISC_SCRATCH_31, param->inpt_buf_addr[2]);
    tahoe_reg_write(dev, INPUT_BUF_ADDR_MSB, ((param->inpt_buf_addr[0] >> 32) & 0x03) | \
                                            (((param->inpt_buf_addr[1] >> 32) & 0x03) << 2) | \
                                            (((param->inpt_buf_addr[2] >> 32) & 0x03) << 4));
    enc_pr(LOG_INFO,"[%s][%d]y:0x%lx, u:0x%lx, v:0x%lx, slice_qp:%d\n", \
        __func__,__LINE__,
        (ulong)param->inpt_buf_addr[0], \
        (ulong)param->inpt_buf_addr[1], \
        (ulong)param->inpt_buf_addr[2], slice_qp);

    //venc_write_register(MFDI_ROTATION_MODE, (handle->rotation_mode & 0x3) << 1 |
    //                                        (handle->mirror_mode & 0x3) << 3);

    //venc_write_register(MFDI_CROP_START, (handle->crop_x & 0x3fff) << 0 |
    //                                    (handle->crop_y & 0x3fff) << 16);
    //venc_write_register(ENC_PARA_CROP_WH, (handle->crop_w & 0x3fff) << 0 |
    //                                        (handle->crop_h & 0x3fff) << 16);

    enable_vrisc_scrw_irq(dev);
    tahoe_reg_write(dev, CMD_OPT_CODE, CMD_ENC_ONE_FRAME);
    data = tahoe_reg_read(dev, CMD_OPT_CODE);

    while (CMD_DONE != data) {
        data = tahoe_reg_read(dev, CMD_OPT_CODE);
    }
    enc_pr(LOG_INFO,"[%s][%d]encode_one_frame end\n", __func__, __LINE__);
}

void vrisc_reset(struct tahoe_device *dev)
{
    tahoe_reg_write(dev,TAHOE_VRISC_CORECFG, 0);
}


void destroy_channel(struct tahoe_device *dev, struct tahoe_inst *pinst)
{
    int data = 0;
    struct tahoe_param *param = &pinst->param;
    enc_pr(LOG_INFO,"[%s][%d]destroy_channel start\n", __func__, __LINE__);
    disable_host_scrw_irq(dev);

    tahoe_reg_write(dev, CHN_ID, param->id);

    enable_vrisc_scrw_irq(dev);

    tahoe_reg_write(dev, CMD_OPT_CODE, CMD_DESTROY_CHN);
    data = tahoe_reg_read(dev, CMD_OPT_CODE);
    while (CMD_DONE != data) {
        data = tahoe_reg_read(dev, CMD_OPT_CODE);
    }
    enc_pr(LOG_INFO,"[%s][%d]destroy_channel end\n", __func__, __LINE__);
}



void tahoe_top_sw_reset(struct tahoe_device *dev)
{
	tahoe_reg_write(dev, TAHOE_TOP_SW_RST, 0x3FFF);
	tahoe_reg_write(dev, TAHOE_TOP_SW_RST, 0);
}

int tahoe_boot(struct tahoe_device *dev) {
    enc_pr(LOG_ERROR, "tahoe boot begin,reg addr:%llx!\n",dev->s_tahoe_register.phys_addr);

    tahoe_reg_write(dev, TAHOE_VRISC_MBASE, dev->fw_buffer.phys_addr);
    tahoe_reg_write(dev, TAHOE_VRISC_MISC, ((dev->fw_buffer.phys_addr >> 32 & 0x03) << 16));

    tahoe_reg_write(dev, TAHOE_VRISC_MPRELOAD,
        (PRELOAD_SIZE << 0) |    // mpreload_size_m1
        (0  << 12) |             // mpreload_axi_id
        (1  << 31));             // mpreload_enable);

    wait_event_interruptible(dev->s_tahoe_drv_context.request_complete,
        (dev->s_tahoe_drv_context.interrupt_reason & IRQ_PRELOAD_DONE));

    enc_pr(LOG_ERROR, "tahoe preload OK!\n");
    tahoe_reg_write(dev, TAHOE_VRISC_CORECFG, ((1 << 0) |    // stop_on_reset release
                             (0 << 1) |    // clkgate_bypass
                             (0 << 2) |    // reset_bypass
                             (0 << 3) ));  // reserved

    enc_pr(LOG_ERROR, "tahoe reset ok!\n");
    wait_event_interruptible(dev->s_tahoe_drv_context.request_complete,
        (dev->s_tahoe_drv_context.interrupt_reason & IRQ_SCR_WRITE));

    enc_pr(LOG_ERROR, "tahoe boot OK!\n");
    return 0;
}


void ds_config(struct tahoe_device *dev)
{
    tahoe_reg_write(dev, DS_PARENT_CHN, 0);
    #if 0
    if (handle) {
        printf("[%s][%d]handle->ds_h:%d\n",__func__,__LINE__, handle->ds_h);
        printf("[%s][%d]handle->ds_w:%d\n",__func__,__LINE__, handle->ds_w);
        printf("[%s][%d]handle->ds_osd:%d\n",__func__,__LINE__, handle->ds_osd);
        printf("[%s][%d]handle->ds_only:%d\n",__func__,__LINE__, handle->ds_only);
        //if (handle->ds_w > 0 && handle->ds_h > 0)
        venc_write_register(DS_PARENT_CHN, ((handle->ds_h & 0xfff) << 14) |  ((handle->ds_w & 0xfff) << 2) | ((handle->ds_osd & 0x1) << 1) | (handle->ds_only & 0x1));
    }
    #endif
}