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
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/dma-buf.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/utils/vformat.h>
#include <linux/amlogic/media/codec_mm/dmabuf_manage.h>
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "vdec.h"
#include "vdec_feature.h"

//static const struct codec_profile_t *vcodec_feature[SUPPORT_VDEC_NUM] = { 0 };

struct vcodec_feature {
	int format;
	int is_v4l;
};

static struct vcodec_feature feature[SUPPORT_VDEC_NUM];

static int vcodec_feature_idx;
static ulong last_time;

static const char * const format_name[] = {
	"ammvdec_mpeg12",
	"ammvdec_mpeg4",
	"ammvdec_h264",
	"ammvdec_mjpeg",
	"ammvdec_real",
	"ammvdec_jpeg",
	"ammvdec_vc1",
	"ammvdec_avs",
	"ammvdec_yuv",
	"ammvdec_h264mvc",
	"ammvdec_h264_4k2k",
	"ammvdec_h265",
	"amvenc_avc",
	"jpegenc",
	"ammvdec_vp9",
	"ammvdec_avs2",
	"ammvdec_av1",
	"ammvdec_avs3",
	"ammvdec_h266",
};

static int vcodec_feature_CC(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l) {
		switch (vformat) {
			case VFORMAT_MPEG12:
			case VFORMAT_H264:
			case VFORMAT_AVS:
				pbuf += snprintf(pbuf, size, "        \"CC subtitle\" : true,\n");
				break;
			default:
				break;
		}
	}

	return pbuf - buf;
}

static int vcodec_feature_report_information(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l) {
		pbuf += snprintf(pbuf, size, "        \"Decoder information report\" : true,\n");
	}

	return pbuf - buf;
}

static int vcodec_feature_i_only_mode(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	switch (vformat) {
		case VFORMAT_MPEG12:
		case VFORMAT_H264:
		case VFORMAT_MPEG4:
		case VFORMAT_HEVC:
		case VFORMAT_AVS2:
			pbuf += snprintf(pbuf, size, "        \"I only mode\" : true,\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}

static int vcodec_feature_dolbyVison(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	switch (vformat) {
		case VFORMAT_H264:
		case VFORMAT_HEVC:
		case VFORMAT_AV1:
			if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXM) &&
				(get_cpu_major_id() != AM_MESON_CPU_MAJOR_ID_T5) &&
				(get_cpu_major_id() != AM_MESON_CPU_MAJOR_ID_T5D) &&
				(get_cpu_major_id() != AM_MESON_CPU_MAJOR_ID_S4) &&
				(get_cpu_major_id() != AM_MESON_CPU_MAJOR_ID_TXHD2)) {
				pbuf += snprintf(pbuf, size, "        \"DolbyVision\" : true,\n");
				pbuf += snprintf(pbuf, size, "        \"multi_frame_dv\" : true,\n");
			}
			break;
		default:
			break;
	}

	return pbuf - buf;
}

static int vcodec_feature_HDR(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	if (is_core_hevc_fmt(vformat))
		pbuf += snprintf(pbuf, size, "        \"HDR\" : true,\n");

	return pbuf - buf;
}


static int vcodec_feature_doublewrite(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;
	int tsize = 0;
	int s;

	s = snprintf(pbuf, size - tsize, "        \"DoubleWrite\" :");
	tsize += s;
	pbuf += s;
	if (is_core_hevc_fmt(vformat)) {
		if (is_support_yuv_1_8_avbc())
			s = snprintf(pbuf, size - tsize, "[\"0\", \"1\", \"2\", \"3\", \"4\", \"8\"");
		else
			s = snprintf(pbuf, size - tsize, "[\"0\", \"1\", \"2\", \"3\", \"4\"");
		tsize += s;
		pbuf += s;
		if (is_support_yuv_only(vformat))
			s = snprintf(pbuf, size - tsize, ", \"0x10\"],\n");
		else
			s = snprintf(pbuf, size - tsize, "],\n");
		tsize += s;
		pbuf += s;
	} else if (is_core_vdec_fmt(vformat)) {
		if ((vformat == VFORMAT_H264) && is_support_h264_mmu())
			s = snprintf(pbuf, size - tsize, "[\"0\", \"1\", \"2\", \"3\", \"4\", \"0x10\"],\n");
		else
			s = snprintf(pbuf, size - tsize, "[\"0x10\"],\n");
		tsize += s;
		pbuf += s;
	}

	return pbuf - buf;
}

static int vcodec_feature_outputmodes(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (is_v4l) {
		pbuf += snprintf(pbuf, size, "        \"outputmode\" : \"%d\",\n",OUTPUT_MODE_VER(1, 0, 0));
	}

	return pbuf - buf;
}

static int vcodec_feature_vdec_fence(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	switch (vformat) {
		case VFORMAT_H264:
		case VFORMAT_HEVC:
		case VFORMAT_VP9:
		case VFORMAT_AV1:
			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXM)
				pbuf += snprintf(pbuf, size, "        \"GameMode\" : true,\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}

static int vcodec_feature_bitdepth(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	switch (vformat) {
		case VFORMAT_HEVC:
		case VFORMAT_VP9:
		case VFORMAT_AVS2:
		case VFORMAT_AV1:
		case VFORMAT_AVS3:
		case VFORMAT_H266:
			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXBB)
				pbuf += snprintf(pbuf, size, "        \"BitDepth\" : \"10\",\n");
			else
				pbuf += snprintf(pbuf, size, "        \"BitDepth\" : \"8\",\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}


static int vcodec_feature_MaxResolution(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	switch (vformat) {
		case VFORMAT_HEVC:
			if (is_t6d_high_speed()) {
				pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"4k60\",\n");
				break;
			} else {
				pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"%s%d\",\n",
					get_hevc_max_resolution_str(), get_hevc_fps_in_max_resolution());
				break;
			}
		case VFORMAT_VP9:
		case VFORMAT_AVS2:
		case VFORMAT_AV1:
		case VFORMAT_AVS3:
		case VFORMAT_H266:
			pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"%s%d\",\n",
				get_hevc_max_resolution_str(), get_hevc_fps_in_max_resolution());
			break;
		case VFORMAT_H264:
			pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"%s%d\",\n",
				get_vdec_max_resolution_str(), get_vdec_fps_in_max_resolution());
			break;
		case VFORMAT_MPEG12:
		case VFORMAT_MPEG4:
		case VFORMAT_VC1:
		case VFORMAT_AVS:
			pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"1080p60\",\n");
			break;
		case VFORMAT_MJPEG:
			pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"4k30\",\n");
			break;
		case VFORMAT_JPEG:
			pbuf += snprintf(pbuf, size, "        \"MaximumResolution\" : \"16K\",\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}

static int vcodec_feature_clock(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	if (is_core_hevc_fmt(vformat)) {
		pbuf += snprintf(pbuf, size, "        \"ClockFrequency\" : \"%dMHZ\",\n", hevcf_max_clk_get());
	} else if (is_core_vdec_fmt(vformat))
		pbuf += snprintf(pbuf, size, "        \"ClockFrequency\" : \"%dMHZ\",\n", vdec_max_clk_get());

	return pbuf - buf;
}

static int vcodec_feature_FCC(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l) {
		switch (vformat) {
			case VFORMAT_HEVC:
			case VFORMAT_H264:
			case VFORMAT_MPEG12:
				pbuf += snprintf(pbuf, size, "        \"Decoder FCC support\" : true,\n");
				break;
			default:
				break;
		}
	}

	return pbuf - buf;
}

static int vcodec_feature_RDMA(u8 *buf, int size, int vformat)
{
	u8 *pbuf = buf;

	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3)
		pbuf += snprintf(pbuf, size, "        \"Decoder RDMA support\" : true,\n");

	return pbuf - buf;
}

static int vcodec_feature_v4ldec_nr(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (is_v4l) {
		pbuf += snprintf(pbuf, size, "        \"V4ldec nr\" : true,\n");
	}

	return pbuf - buf;
}

static int vcodec_feature_ge2d_wrapper(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (is_v4l && (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T7)) {
		pbuf += snprintf(pbuf, size, "        \"Ge2d wrapper\" : true,\n");
	}

	return pbuf - buf;
}

static int vcodec_feature_DMABUF_heap(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	pbuf += snprintf(pbuf, size, "        \"DMA buffer heap\" : true,\n");

	return pbuf - buf;
}

static int vcodec_feature_dynamic_buffer_management(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (is_v4l) {
		pbuf += snprintf(pbuf, size, "        \"Dynamic buffer management\" : true,\n");
	}

	return pbuf - buf;
}

static int vcodec_feature_es_dma_mode(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (is_v4l) {
		pbuf += snprintf(pbuf, size, "        \"Es dma mode\" : true,\n");
	}

	return pbuf - buf;
}

extern u32 force_no_head_mode;

static u32 is_support_no_head_mode(void)
{
	if (force_no_head_mode & 0x80)
		return force_no_head_mode & 0xf;

	return 1;
}

static int vcodec_feature_no_head_mode(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l)
		return 0;

	if (!is_support_no_head_mode() || !dmabuf_manage_support_nohead())
		return 0;

	if (vformat == VFORMAT_VP9 || vformat == VFORMAT_AV1)
		pbuf += snprintf(pbuf, size, "        \"No head mode\" : true,\n");

	return pbuf - buf;
}

static int vcodec_feature_avbcd_mode(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l)
		return 0;

	if (!is_support_avbc_wrapper())
		return 0;

	switch (vformat) {
		case VFORMAT_HEVC:
		case VFORMAT_VP9:
		case VFORMAT_AV1:
		case VFORMAT_H264:
			pbuf += snprintf(pbuf, size, "        \"AVBCD mode\" : true,\n");
			if (is_support_hw_avbcd())
				pbuf += snprintf(pbuf, size, "        \"AVBCD HW mode\" : true,\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}

static int vcodec_feature_profile_and_level(u8 *buf, int size, int vformat, int is_v4l) {
	u8 *pbuf = buf;

	// NOTE: hard code, according to chip.c:vcodec_profile_level_init(), may be need modified together
	switch (vformat)
	{
		case VFORMAT_MPEG12:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\"],\n");
			break;
		case VFORMAT_MPEG4:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"ASP\"],\n");
			break;
		case VFORMAT_H264:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Baseline\", \"Main\", \"High\"],\n");
			break;
		case VFORMAT_MJPEG:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"unlimited pixel resolution\"],\n");
			break;
		case VFORMAT_REAL:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Softdec\"],\n");
			break;
		case VFORMAT_JPEG:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"unlimited pixel resolution\"],\n");
			break;
		case VFORMAT_VC1:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Simple\", \"Main\", \"Advanced\"],\n");
			break;
		case VFORMAT_AVS:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"JiZhun Profile\"],\n");
			break;
		case VFORMAT_YUV:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Softdec\"],\n");
			break;
		case VFORMAT_H264MVC:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\", \"Main10\", \"High\"],\n");
			break;
		case VFORMAT_H264_4K2K:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Baseline\", \"Main\", \"High\"],\n");
			break;
		case VFORMAT_HEVC:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\", \"Main10\"],\n");
			break;
		case VFORMAT_H264_ENC:
			break;
		case VFORMAT_JPEG_ENC:
			break;
		case VFORMAT_VP9:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Profile-0\", \"Profile-2\"],\n");
			break;
		case VFORMAT_AVS2:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main picture\", \"Main\", \"Main10\"],\n");
			break;
		case VFORMAT_AV1:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\", \"Main10\"],\n");
			break;
		case VFORMAT_AVS3:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\", \"Main10\"],\n");
			break;
		case VFORMAT_H266:
			pbuf += snprintf(pbuf, size, "        \"profile\" : [\"Main\", \"Main10\"],\n");
			break;
		default:
			break;
	}

	if (pbuf != buf) {
		pbuf += snprintf(pbuf, size, "        \"level\" : %d,\n", get_codec_support_level(vformat));
	}

	return pbuf - buf;
}

static int vcodec_feature_vc1_multiple(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;

	if (!is_v4l)
		return 0;

	switch (vformat) {
		case VFORMAT_VC1:
			pbuf += snprintf(pbuf, size, "        \"Multiple Instance\" : true,\n");
			break;
		default:
			break;
	}

	return pbuf - buf;
}

extern u32 enable_scatter_input_feature;

static int vcodec_feature_scatter_input(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;
	bool need_report_feature = false;

	if (enable_scatter_input_feature & 0x80) {
		need_report_feature = !!(enable_scatter_input_feature & 1);
		if (!need_report_feature)
			return 0;
	}

	if (!is_v4l)
		return 0;

	pbuf += snprintf(pbuf, size, "        \"Scatter Input\" : %s,\n", is_support_scatter_input() ? "true" : "false");

	return pbuf - buf;
}

int vcodec_feature_get_feature(u8 *buf, int size, int vformat, int is_v4l)
{
	u8 *pbuf = buf;
	int tsize = 0;
	int s;

	s = snprintf(pbuf, size - tsize, "    \"%s%s\": ", format_name[vformat], is_v4l ? "_v4l" : "");
	tsize += s;
	pbuf += s;

	s = snprintf(pbuf, size - tsize, "{\n");
	tsize += s;
	pbuf += s;

	s = vcodec_feature_CC(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_report_information(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_vdec_fence(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_i_only_mode(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_dolbyVison(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_HDR(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_doublewrite(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_outputmodes(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_bitdepth(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_MaxResolution(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_clock(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_FCC(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_RDMA(pbuf, size - tsize, vformat);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_v4ldec_nr(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_ge2d_wrapper(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_DMABUF_heap(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_dynamic_buffer_management(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_es_dma_mode(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_no_head_mode(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_avbcd_mode(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_profile_and_level(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_vc1_multiple(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	s = vcodec_feature_scatter_input(pbuf, size - tsize, vformat, is_v4l);
	tsize += s;
	pbuf += s;

	// erase last ','    ',\n' -- > '\n'
	pbuf -= 2;
	tsize -= 2;
	s = snprintf(pbuf, size - tsize, "\n");
	tsize += s;
	pbuf += s;

	/*s = snprintf(pbuf, size - tsize, "        \"UcodeVersionRequest\" : \"0.3.10\",\n");
	tsize += s;
	pbuf += s;
	*/
	s = snprintf(pbuf, size - tsize, "    },\n");
	tsize += s;
	pbuf += s;

	return pbuf - buf;
}


ssize_t vcodec_feature_read(char *buf)
{
	static int read_count;
	char *pbuf = buf;

	if (jiffies - last_time > 5 * HZ) {
		read_count = 0;
		/*timeout :not continue dump,dump from first. */
	}

	if (vcodec_feature_idx > 0) {
		if (read_count == 0)
			pbuf += snprintf(pbuf, PAGE_SIZE - (pbuf - buf), "{\n");
		pbuf += vcodec_feature_get_feature(pbuf, PAGE_SIZE - (pbuf - buf),
			feature[read_count].format, feature[read_count].is_v4l);
		read_count++;

		if (read_count >= vcodec_feature_idx) {

			pbuf -= 2;
			pbuf += snprintf(pbuf, PAGE_SIZE - (pbuf - buf), "\n");

			read_count = 0;
			pbuf += snprintf(pbuf, PAGE_SIZE - (pbuf - buf), "}");
		}
	}
	last_time = jiffies;
	return pbuf - buf;
}
EXPORT_SYMBOL(vcodec_feature_read);

ssize_t vcodec_feature_get(u64 ptr, int size, bool is_v4l)
{
	void __user *user_ptr = (void __user *)((uintptr_t)ptr);
	char *pbuf = NULL;
	char *buf = NULL;
	int i;

	if (!size || !user_ptr)
		return 0;

	buf = kzalloc(sizeof(char) * (size + 1), GFP_KERNEL);
	if (!buf) {
		pr_err("failed alloc buf for buff_show\n");
		return 0;
	}
	pbuf = buf;
	if (size == 1) {
		pbuf += snprintf(pbuf, size, "1");  //check support
	} else {
		pbuf += snprintf(pbuf, size, "{\n");
		for (i = 0; i < vcodec_feature_idx; i ++) {
			if (feature[i].is_v4l == is_v4l) {
				pbuf += vcodec_feature_get_feature(pbuf, size - (pbuf - buf),
					feature[i].format, feature[i].is_v4l);
			}
		}
		pbuf += snprintf(pbuf, size - (pbuf - buf), "}");
	}
	if (copy_to_user(user_ptr, buf, size)) {
		pr_err("feature data copy to user failed\n");
	    kfree(buf);
	    return 0;
	}

	kfree(buf);

	return pbuf - buf;
}
EXPORT_SYMBOL(vcodec_feature_get);

int vcodec_feature_register(int vformat, int is_v4l)
{
	if ((vcodec_feature_idx < SUPPORT_VDEC_NUM) && is_support_format(vformat)) {
		feature[vcodec_feature_idx].format = vformat;
		feature[vcodec_feature_idx].is_v4l = is_v4l;
		vcodec_feature_idx++;
		//pr_debug("regist %s codec profile\n", vdec_profile->name);
	}

	return 0;
}
EXPORT_SYMBOL(vcodec_feature_register);


