// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */
#include <linux/cdev.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/of.h>
#include <linux/ctype.h>
#include <linux/kallsyms.h>
#include <linux/cma.h>
#include <linux/extcon-provider.h>
#include <linux/mm.h>
#include <linux/amlogic/gki_module.h>
#include "media_main.h"

//#define DEBUG
#define call_sub_init(func) \
{ \
	int ret = 0; \
	ret = func(); \
	pr_debug("call %s() ret=%d\n", #func, ret); \
}

static int __init media_main_init(void)
{
	pr_debug("### %s() start\n", __func__);
	call_sub_init(vpu_init);
	call_sub_init(media_configs_system_init);
	call_sub_init(dmabuf_manage_init);
	call_sub_init(codec_mm_module_init);
	call_sub_init(resman_init);
	call_sub_init(proxy_init);
	call_sub_init(codec_io_init);
	call_sub_init(vdec_reg_ops_init);
	call_sub_init(aml_vclk_init_module);
	call_sub_init(vout_mux_init);
	call_sub_init(vrr_init);
	call_sub_init(dsc_enc_init);
	call_sub_init(amcanvas_init);
	call_sub_init(amrdma_init);
	call_sub_init(hdcptx_tee_comm_if_init);
	call_sub_init(meson_tx_phy_drv_init);
	call_sub_init(meson_tx_clk_drv_init);
	call_sub_init(amhdmitx_init);
	call_sub_init(dptx_init);
	call_sub_init(aml_vdac_init);
	call_sub_init(cvbs_init_module);
	call_sub_init(lcd_resman_init);
	call_sub_init(eDPTX_init);
	call_sub_init(lcd_init);
	call_sub_init(aml_lcd_extern_i2c_dev_init);
	call_sub_init(aml_bl_extern_i2c_init);
	call_sub_init(aml_lcd_extern_init);
	call_sub_init(aml_bl_init);
	call_sub_init(aml_bl_extern_init);
	call_sub_init(ldim_dev_init);
	call_sub_init(ambilight_init);
	call_sub_init(plcd_spi_device_init);
	call_sub_init(peripheral_lcd_init);
	call_sub_init(dummy_venc_init);
	call_sub_init(vout_sys_serve_init);
	call_sub_init(vout_init_module);
	call_sub_init(vout2_init_module);
	call_sub_init(vout3_init_module);
	call_sub_init(vpu_security_init);
	call_sub_init(osd_init_module);
	call_sub_init(ion_device_create_init);
	call_sub_init(ion_system_contig_heap_create_init);
	call_sub_init(ion_system_heap_create_init);
	call_sub_init(ion_init);
	call_sub_init(add_meson_cma_heap);
	call_sub_init(amlogic_heap_secure_dma_buf_init);
	call_sub_init(attach_uvm_processor_init);
	call_sub_init(vfm_class_init);
	call_sub_init(ge2d_init_module);
	call_sub_init(vicp_init_module);
	call_sub_init(configs_init_devices);
	call_sub_init(lut_dma_init);
	call_sub_init(vdin_drv_init);
	call_sub_init(video_init);
	call_sub_init(video_provider_init_module);
	call_sub_init(ppmgr_init_module);
	call_sub_init(videosync_init);
	call_sub_init(picdec_init_module);
	call_sub_init(amdolby_vision_init);
	call_sub_init(tsync_module_init);
	call_sub_init(tsync_pcr_init);
	call_sub_init(video_composer_module_init);
	call_sub_init(videodisplay_module_init);
	call_sub_init(meson_videotunnel_init);
	call_sub_init(vdetect_init);
	call_sub_init(videoqueue_init);
	call_sub_init(aml_vecm_init);
	call_sub_init(ionvideo_init);
#ifndef CONFIG_PREEMPT_RT
	call_sub_init(v4lvideo_init);
#endif
	call_sub_init(amlvideo_init);
	call_sub_init(amlvideo2_init);
	call_sub_init(dil_init);
	call_sub_init(di_module_init);
#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	call_sub_init(dim_module_init);
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
	call_sub_init(dpss_module_init);
#endif
	call_sub_init(cec_init);
	call_sub_init(gdc_driver_init);
	call_sub_init(adc_init);
	call_sub_init(tvafe_drv_init);
	call_sub_init(vbi_init);
	call_sub_init(tvafe_avin_detect_init);
	call_sub_init(amvdec_656in_init_module);
	call_sub_init(amvdec_csi_init_module);
	call_sub_init(hdmirx_init);
	call_sub_init(dsc_dec_init);
	call_sub_init(hld_init);
	call_sub_init(viuin_init_module);
	call_sub_init(aml_atvdemod_init);
	call_sub_init(aml_dtvdemod_init);
	call_sub_init(msync_init);
	call_sub_init(frc_init);
	call_sub_init(amlogic_system_secure_dma_buf_init);
	call_sub_init(amlogic_codec_mm_dma_buf_init);
	call_sub_init(amlogic_clear_es_dma_buf_init);
	call_sub_init(amprime_sl_init);
	call_sub_init(di_process_module_init);
	call_sub_init(dpss_process_module_init);
	call_sub_init(v2d_module_init);
	call_sub_init(vpq_init);
	call_sub_init(vpp_drv_init);
	call_sub_init(video_pipe_adapter_module_init);
	pr_info("### %s() end\n", __func__);
	return 0;
}

static void __exit media_main_exit(void)
{
	meson_videotunnel_exit();
	vdetect_exit();
	msync_exit();
	hdcptx_tee_comm_if_exit();
}
MODULE_IMPORT_NS(DMA_BUF);
module_init(media_main_init);
module_exit(media_main_exit);
MODULE_LICENSE("GPL v2");
