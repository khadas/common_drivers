/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

static void c4_ipp_rdma_cfg_write(struct c4_isp_device *isp, u32 reg)
{
	struct c4_ipp_rdma_info *ipp_rdma_info;
	struct c4_isp_rdma_reg *rdma_ipp_cfg;
	unsigned int i;

	if (!isp->rdma_en || !isp->ipp_rdma_work)
		return;

	ipp_rdma_info = isp->ipp_rdma_info;
	rdma_ipp_cfg = ipp_rdma_info->rdma_cfg.vaddr;

	for (i = 0; i < ipp_rdma_info->rdma_cfg_cnt; i++) {
		if (rdma_ipp_cfg[i].addr == reg) {
			rdma_ipp_cfg[i].value = c4_isp_base_hw_read(isp, reg);
			break;
		}
	}

	if (i == ipp_rdma_info->rdma_cfg_cnt) {
		rdma_ipp_cfg[i].addr = reg;
		rdma_ipp_cfg[i].value = c4_isp_base_hw_read(isp, reg);

		ipp_rdma_info->rdma_cfg_cnt++;
	}
}

u32 c4_isp_base_hw_read(struct c4_isp_device *isp, u32 reg)
{
	return readl(isp->base + reg);
}

void c4_isp_base_hw_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	writel(val, isp->base + reg);

	c4_ipp_rdma_cfg_write(isp, reg);
}

void c4_isp_base_hw_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val)
{
	u32 orig, tmp;

	orig = c4_isp_base_hw_read(isp, reg);

	tmp = orig & ~mask;
	tmp |= val & mask;

	if (tmp != orig)
		c4_isp_base_hw_write(isp, reg, tmp);
}

static void c4_isp_base_rdma_init_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;
	struct c4_isp_rdma_reg *rdma_init = isp->febe_rdma_init.vaddr;
	u32 reg_idx = reg >> 2;

	rdma_base[reg_idx].value = val;

	rdma_init[isp->febe_rdma_init_reg_cnt].addr = reg;
	rdma_init[isp->febe_rdma_init_reg_cnt].value = val;

	isp->febe_rdma_init_reg_cnt++;
}

static void c4_isp_base_rdma_cfg_write_reg(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;
	struct c4_isp_rdma_reg *rdma_cfg = isp->febe_rdma_cfg.vaddr;
	u32 reg_idx = reg >> 2;

	if (rdma_base[reg_idx].index == 0xffff) {
		rdma_cfg[isp->febe_rdma_cfg_reg_cnt].addr = reg;
		rdma_cfg[isp->febe_rdma_cfg_reg_cnt].value = val;

		rdma_base[reg_idx].value = val;
		rdma_base[reg_idx].index = isp->febe_rdma_cfg_reg_cnt;

		isp->febe_rdma_cfg_reg_cnt++;
	} else {
		rdma_base[reg_idx].value = val;
		rdma_cfg[rdma_base[reg_idx].index].value = val;
	}
}

static void c4_isp_base_rdma_cfg_write_lut(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;
	struct c4_isp_rdma_reg *rdma_cfg = isp->febe_rdma_cfg.vaddr;
	u32 reg_idx = reg >> 2;

	if (rdma_base[reg_idx].status != C4_ISP_RDMA_LUT_BEGIN)
		return;

	if (rdma_cfg[rdma_base[reg_idx].curr].addr == 0xffffffff) {
		rdma_cfg[rdma_base[reg_idx].curr].addr = reg;
		rdma_cfg[rdma_base[reg_idx].curr].value = val;

		rdma_base[reg_idx].curr++;
		isp->febe_rdma_cfg_reg_cnt++;
	} else {
		rdma_cfg[rdma_base[reg_idx].curr].value = val;
		rdma_base[reg_idx].curr++;
	}
}

static void c4_isp_base_rdma_cfg_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;

	if (rdma_base[reg >> 2].type == C4_ISP_RDMA_REG_NORMAL)
		c4_isp_base_rdma_cfg_write_reg(isp, reg, val);
	else
		c4_isp_base_rdma_cfg_write_lut(isp, reg, val);
}

void c4_isp_base_rdma_set_lut_sign(struct c4_isp_device *isp, u32 reg, u16 status)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;
	u32 reg_idx = reg >> 2;

	if (!isp->rdma_en)
		return;

	rdma_base[reg_idx].type = C4_ISP_RDMA_REG_LUT;
	rdma_base[reg_idx].status = status;

	if (rdma_base[reg_idx].index == 0xffff)
		rdma_base[reg_idx].index = isp->febe_rdma_cfg_reg_cnt;

	rdma_base[reg_idx].curr = rdma_base[reg_idx].index;
}

u32 c4_isp_base_read(struct c4_isp_device *isp, u32 reg)
{
	struct c4_isp_rdma_base_reg *rdma_base = isp->febe_rdma_base.vaddr;

	if (isp->rdma_en)
		return rdma_base[reg >> 2].value;
	else
		return readl(isp->base + reg);
}

void c4_isp_base_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_ipp_rdma_info *ipp_rdma_info;
	struct c4_isp_rdma_reg *rdma_ipp_init;

	if (isp->rdma_en) {
		ipp_rdma_info = isp->ipp_rdma_info;
		rdma_ipp_init = ipp_rdma_info->rdma_init.vaddr;

		if (isp->rdma_wr_phase == C4_ISP_RDMA_WR_INIT)
			c4_isp_base_rdma_init_write(isp, reg, val);
		else
			c4_isp_base_rdma_cfg_write(isp, reg, val);

		if (isp->ipp_rdma_work) {
			rdma_ipp_init[ipp_rdma_info->rdma_init_cnt].addr = reg;
			rdma_ipp_init[ipp_rdma_info->rdma_init_cnt].value = val;

			ipp_rdma_info->rdma_init_cnt++;
		}
	} else {
		writel(val, isp->base + reg);
	}
}

void c4_isp_base_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val)
{
	u32 orig, tmp;

	orig = c4_isp_base_read(isp, reg);

	tmp = orig & ~mask;
	tmp |= val & mask;

	if (tmp != orig)
		c4_isp_base_write(isp, reg, tmp);
}

void c4_isp_disp_hw_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	writel(val, isp->disp + reg);
}

u32 c4_isp_disp_hw_read(struct c4_isp_device *isp, u32 reg)
{
	return readl(isp->disp + reg);
}

void c4_isp_disp_hw_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val)
{
	void __iomem *addr = isp->disp + reg;
	u32 orig, tmp;

	orig = readl(addr);

	tmp = orig & ~mask;
	tmp |= val & mask;

	if (tmp != orig)
		writel(tmp, addr);
}

static void c4_isp_disp_rdma_init_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	struct c4_isp_rdma_reg *rdma_base = isp->disp_rdma_base.vaddr;
	struct c4_isp_rdma_reg *rdma_init = isp->disp_rdma_init.vaddr;
	u32 reg_idx = reg >> 2;

	rdma_base[reg_idx].value = val;

	rdma_init[isp->disp_rdma_init_reg_cnt].addr = rdma_base[reg_idx].addr;
	rdma_init[isp->disp_rdma_init_reg_cnt].value = val;

	isp->disp_rdma_init_reg_cnt++;
}

u32 c4_isp_disp_read(struct c4_isp_device *isp, u32 reg)
{
	struct c4_isp_rdma_reg *rdma_base = isp->disp_rdma_base.vaddr;

	if (isp->rdma_en)
		return rdma_base[reg >> 2].value;
	else
		return readl(isp->disp + reg);
}

void c4_isp_disp_write(struct c4_isp_device *isp, u32 reg, u32 val)
{
	if (isp->rdma_en) {
		if (isp->rdma_wr_phase == C4_ISP_RDMA_WR_INIT)
			c4_isp_disp_rdma_init_write(isp, reg, val);
	} else {
		writel(val, isp->disp + reg);
	}
}

void c4_isp_disp_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val)
{
	u32 orig, tmp;

	orig = c4_isp_disp_read(isp, reg);

	tmp = orig & ~mask;
	tmp |= val & mask;

	if (tmp != orig)
		c4_isp_disp_write(isp, reg, tmp);
}

static int c4_isp_pps_calc_bgn(s64 out_bgn,int ini_phs_inte,
			       int ini_phs_frac, int step, int tap_ofst0){
	s64 in_bgn_tmp = out_bgn * step;
	int in_bgn;

	in_bgn_tmp += ini_phs_frac;
	in_bgn_tmp = in_bgn_tmp >> 24;
	in_bgn = in_bgn_tmp + ini_phs_inte - tap_ofst0;
	in_bgn = ((in_bgn < 0) || (out_bgn == 0)) ? 0 : in_bgn;

	return in_bgn;
}

static int c4_isp_pps_calc_end(s64 in_end,int ini_phs_inte,
			       int ini_phs_frac, int step, int tap_ofst1, int tile_end){
	s64 out_end_tmp;
	s64 in_end_tmp;
	int out_end;

	if (step > 0) {
		out_end_tmp = in_end - ini_phs_inte - tap_ofst1;
		out_end_tmp = out_end_tmp << 24;
		out_end_tmp = out_end_tmp - ini_phs_frac;

		in_end_tmp = (in_end + 1) << 24;
		out_end_tmp = (tile_end == 1) ? in_end_tmp : out_end_tmp;

		out_end = (in_end == 0)  ?  0 : div_s64(out_end_tmp, step);
		out_end = (tile_end == 1) ? out_end - 1 : out_end;
	} else {
		out_end = 0;
	}

	return out_end;
}

static void c4_isp_pps_calc_act(struct c4_isp_resizer *resizers,
				struct c4_isp_pps_params *pps, int hv_mode)
{
	u32 (*shrk_out_hbgn)[C4_OPP_TILE_NUM_MAX] = pps->shrk_out_hbgn;
	u32 (*shrk_out_hend)[C4_OPP_TILE_NUM_MAX] = pps->shrk_out_hend;
	u32 (*shrk_in_hbgn)[C4_OPP_TILE_NUM_MAX] = pps->shrk_in_hbgn;
	u32 (*shrk_in_hend)[C4_OPP_TILE_NUM_MAX] = pps->shrk_in_hend;
	u32 (*scale_out_hbgn)[C4_OPP_TILE_NUM_MAX] = pps->scale_out_hbgn;
	u32 (*scale_out_hbgn_chrm)[C4_OPP_TILE_NUM_MAX] = pps->scale_out_hbgn_chrm;
	u32 (*scale_out_hend)[C4_OPP_TILE_NUM_MAX] = pps->scale_out_hend;
	u32 (*scale_out_hend_chrm)[C4_OPP_TILE_NUM_MAX] = pps->scale_out_hend_chrm;
	u32 (*scale_in_hbgn)[C4_OPP_TILE_NUM_MAX] = pps->scale_in_hbgn;
	u32 (*scale_in_hbgn_chrm)[C4_OPP_TILE_NUM_MAX] = pps->scale_in_hbgn_chrm;
	u32 (*scale_in_hend)[C4_OPP_TILE_NUM_MAX] = pps->scale_in_hend;
	u32 (*scale_in_hend_chrm)[C4_OPP_TILE_NUM_MAX] = pps->scale_in_hend_chrm;
	u32 (*opp_in_hbgn)[C4_OPP_TILE_NUM_MAX] = pps->opp_in_hbgn;
	u32 (*opp_in_hend)[C4_OPP_TILE_NUM_MAX] = pps->opp_in_hend;
	u16 *isp_in_hbgn = pps->isp_in_hbgn;
	u16 *isp_in_hend = pps->isp_in_hend;

	u32 tile_end[C4_ISP_RSZ_MAX] = { 0 };
	u32 in_hend = 0;
	u32 tile_hpos;
	u32 frm_out_size[C4_ISP_RSZ_MAX];
	u32 frm_in_size;
	u32 sc_en[C4_ISP_RSZ_MAX];
	u32 shrk_en[C4_ISP_RSZ_MAX];
	u32 crop_en[C4_ISP_RSZ_MAX];
	u32 shrk_ratio[C4_ISP_RSZ_MAX];
	u32 luma_init_phs_inte[C4_ISP_RSZ_MAX];
	u32 luma_init_phs_frac[C4_ISP_RSZ_MAX];
	u32 chrm_init_phs_inte[C4_ISP_RSZ_MAX];
	u32 chrm_init_phs_frac[C4_ISP_RSZ_MAX];
	u32 phase_step[C4_ISP_RSZ_MAX];
	u32 luma_tap_ofst0[C4_ISP_RSZ_MAX];
	u32 luma_tap_ofst1[C4_ISP_RSZ_MAX];
	u32 chrm_tap_ofst0[C4_ISP_RSZ_MAX];
	u32 chrm_tap_ofst1[C4_ISP_RSZ_MAX];
	u32 crop_bgn[C4_ISP_RSZ_MAX];
	u32 crop_end[C4_ISP_RSZ_MAX];
	u32 tile_align_num[C4_ISP_RSZ_MAX];
	u32 opp_in_hbgn_min[C4_ISP_RSZ_MAX];
	u32 isp_in_hbgn_min;
	bool mid_alive[C4_ISP_RSZ_MAX] = { false };
	u32 i;

	for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
		frm_out_size[i] = (hv_mode == C4_ISP_HV_MODE_HORIZONTAL) ?
				  resizers[i].dst_hsize : resizers[i].dst_vsize;
		sc_en[i] = pps->postsc_en[i];
		shrk_en[i] = pps->shrk_en[i] ? 1 : 0;
		crop_en[i] = pps->crop_en[i] ? 1 : 0;
		tile_align_num[i] = pps->tile_align_num[i];
		shrk_ratio[i] = (hv_mode == C4_ISP_HV_MODE_HORIZONTAL) ? (1 << pps->shrk_ratio[i]) : pps->shrk_ratio[i];

		luma_init_phs_inte[i] = 0;
		luma_init_phs_frac[i] = 0;
		chrm_init_phs_inte[i] = 0;
		chrm_init_phs_frac[i] = 0;

		phase_step[i] = pps->postsc_phase_step[i];

		luma_tap_ofst0[i] = pps->postsc_tap_num[i] / 2 - 1;
		luma_tap_ofst1[i] = pps->postsc_tap_num[i] / 2;
		chrm_tap_ofst0[i] = pps->postsc_chrm_tap_num[i] / 2 - 1;
		chrm_tap_ofst1[i] = pps->postsc_chrm_tap_num[i] / 2;

		crop_bgn[i] = pps->crop_bgn[i];
		crop_end[i] = pps->crop_end[i];
	}

	frm_in_size = pps->frm_size;
	frm_in_size = frm_in_size % 2 ? frm_in_size - 1 : frm_in_size;

	tile_hpos = 0;

	while (in_hend < (frm_in_size - 1)) {
		for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
			if (!tile_end[i]) {
				if (tile_hpos > 0) {
					for (u32 j = 0; j < tile_hpos; j++) {
						if (pps->tile_alive[i][j] == 1)
							mid_alive[i] = true;
					}
				}

				shrk_out_hbgn[i][tile_hpos] = tile_hpos == 0 ? 0 :
							      mid_alive[i] == false ? 0 :
							      shrk_out_hend[i][tile_hpos - 1] + 1;
				shrk_in_hbgn[i][tile_hpos] = shrk_en[i] ?
							     shrk_out_hbgn[i][tile_hpos] * shrk_ratio[i] :
							     shrk_out_hbgn[i][tile_hpos];

				scale_out_hbgn[i][tile_hpos] = shrk_in_hbgn[i][tile_hpos];
				scale_out_hbgn_chrm[i][tile_hpos] = scale_out_hbgn[i][tile_hpos] >> 1;

				if (sc_en[i]) {
					scale_in_hbgn[i][tile_hpos] =
						c4_isp_pps_calc_bgn(scale_out_hbgn[i][tile_hpos],
								    luma_init_phs_inte[i],
								    luma_init_phs_frac[i],
								    phase_step[i],
								    luma_tap_ofst0[i]);
					scale_in_hbgn_chrm[i][tile_hpos] =
						c4_isp_pps_calc_bgn(scale_out_hbgn_chrm[i][tile_hpos],
								    chrm_init_phs_inte[i],
								    chrm_init_phs_frac[i],
								    phase_step[i],
								    chrm_tap_ofst0[i]);

					scale_in_hbgn[i][tile_hpos] = MIN(scale_in_hbgn[i][tile_hpos],
									  scale_in_hbgn_chrm[i][tile_hpos] << 1);
				} else {
					scale_in_hbgn[i][tile_hpos] = MIN(scale_out_hbgn[i][tile_hpos],
									  scale_out_hbgn_chrm[i][tile_hpos] << 1);
				}

				scale_in_hbgn[i][tile_hpos] = (scale_in_hbgn[i][tile_hpos] >> 1) << 1;

				if (crop_en[i])
					opp_in_hbgn[i][tile_hpos] = scale_in_hbgn[i][tile_hpos] + pps->crop_bgn[i];
				else
					opp_in_hbgn[i][tile_hpos] = scale_in_hbgn[i][tile_hpos];
			}
		}

		isp_in_hbgn_min = (tile_hpos == 0) ? 0 : isp_in_hend[tile_hpos - 1] + 1;

		for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
			opp_in_hbgn_min[i] = tile_end[i] ? 16384 : opp_in_hbgn[i][tile_hpos];
			isp_in_hbgn_min = MIN(isp_in_hbgn_min, opp_in_hbgn_min[i]);
		}

		isp_in_hbgn[tile_hpos] = (tile_hpos==0) ? 0 : isp_in_hbgn_min;
		isp_in_hend[tile_hpos] = isp_in_hbgn[tile_hpos] + pps->tile_size;
		isp_in_hend[tile_hpos] = MIN(isp_in_hend[tile_hpos],frm_in_size);
		isp_in_hend[tile_hpos] = isp_in_hend[tile_hpos] - 1;

		pps->tile_in_bgn[tile_hpos] = tile_hpos == 0 ? 0 : isp_in_hbgn[tile_hpos];
		pps->tile_in_end[tile_hpos] = isp_in_hend[tile_hpos];

		for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
			if (!tile_end[i]) {
				if (crop_en[i]) {
					tile_end[i] = isp_in_hend[tile_hpos] >= crop_end[i] ? 1 : 0;

					if (isp_in_hend[tile_hpos] >= crop_bgn[i]) {
						opp_in_hend[i][tile_hpos] = MIN(isp_in_hend[tile_hpos],crop_end[i]);
						scale_in_hend[i][tile_hpos] = opp_in_hend[i][tile_hpos] - crop_bgn[i];
					} else {
						scale_in_hend[i][tile_hpos] = 0;
					}
				} else {
					tile_end[i] = isp_in_hend[tile_hpos] >= (frm_in_size - 1) ? 1 : 0;
					opp_in_hend[i][tile_hpos] = isp_in_hend[tile_hpos];
					scale_in_hend[i][tile_hpos] = opp_in_hend[i][tile_hpos];
				}

				scale_in_hend_chrm[i][tile_hpos] = scale_in_hend[i][tile_hpos] >> 1;

				if (sc_en[i]) {
					scale_out_hend[i][tile_hpos] =
						c4_isp_pps_calc_end(scale_in_hend[i][tile_hpos],
								    luma_init_phs_inte[i],
								    luma_init_phs_frac[i],
								    phase_step[i],
								    luma_tap_ofst1[i],
								    tile_end[i]);

					scale_out_hend_chrm[i][tile_hpos] =
						c4_isp_pps_calc_end(scale_in_hend_chrm[i][tile_hpos],
								    chrm_init_phs_inte[i],
								    chrm_init_phs_frac[i],
								    phase_step[i],
								    chrm_tap_ofst1[i],
								    tile_end[i]);
					scale_out_hend[i][tile_hpos] = MIN(scale_out_hend[i][tile_hpos],
									   (scale_out_hend_chrm[i][tile_hpos] << 1) + 1);
				} else {
					scale_out_hend[i][tile_hpos] = MIN(scale_in_hend[i][tile_hpos],
									   (scale_in_hend_chrm[i][tile_hpos] << 1) + 1);
				}

				shrk_in_hend[i][tile_hpos] = scale_out_hend[i][tile_hpos];

				if (shrk_en[i])
					shrk_out_hend[i][tile_hpos] = (shrk_in_hend[i][tile_hpos] + 1) / shrk_ratio[i];
				else
					shrk_out_hend[i][tile_hpos] = shrk_in_hend[i][tile_hpos] + 1;

				shrk_out_hend[i][tile_hpos] = shrk_out_hend[i][tile_hpos] / tile_align_num[i] * tile_align_num[i];

				if (shrk_out_hend[i][tile_hpos] > frm_out_size[i]) {
					shrk_out_hend[i][tile_hpos] = frm_out_size[i];
					tile_end[i] = 1;
				}

				shrk_out_hend[i][tile_hpos] = shrk_out_hend[i][tile_hpos] - 1;

				if (shrk_out_hend[i][tile_hpos] - shrk_out_hbgn[i][tile_hpos] < C4_OPP_TILE_OUT_SIZE_MAX &&
				    shrk_out_hend[i][tile_hpos] != (frm_out_size[i] - 1)) {
					pps->tile_alive[i][tile_hpos] = 0;
					shrk_out_hend[i][tile_hpos] = tile_hpos == 0 ? 0 : shrk_out_hend[i][tile_hpos-1];
				} else {
					pps->tile_alive[i][tile_hpos] = 1;
				}
			}
		}

		tile_hpos++;
		in_hend = pps->tile_in_end[tile_hpos - 1];
	}

	pps->tile_inum = tile_hpos;

	for (u32 j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++) {
		pps->tile_onum[j] = 0;

		for (i = 0; i < pps->tile_inum; i++) {
			if (pps->tile_alive[j][i] == 1) {
				pps->tile_out_bgn[j][pps->tile_onum[j]] = shrk_out_hbgn[j][i];
				pps->tile_out_end[j][pps->tile_onum[j]] = shrk_out_hend[j][i];
				pps->tile_onum[j]++;
			}
		}
	}
}

static void c4_isp_pps_calc_log(struct c4_isp_device *isp,
				struct c4_isp_pps_params *pps)
{
	u32 i, j;

	for (i = 0; i < pps->tile_inum; i++)
		dev_dbg(isp->dev, "isp_in_hbgn [%2d]=%4d isp_in_hend [%2d]=%4d\n",
			i, pps->isp_in_hbgn[i], i, pps->isp_in_hend[i]);

	for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++)
		for (i=0;i<pps->tile_inum;i++)
			dev_dbg(isp->dev, "scale_in_hbgn [%2d][%2d]=%4d scale_in_hend [%2d][%2d]=%4d\n",
				j, i, pps->scale_in_hbgn[j][i], j, i, pps->scale_in_hend[j][i]);

	for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++)
		for (i=0;i<pps->tile_inum;i++)
			dev_dbg(isp->dev, "scale_out_hbgn[%2d][%2d]=%4d scale_out_hend[%2d][%2d]=%4d\n",
				j, i, pps->scale_out_hbgn[j][i], j, i, pps->scale_out_hend[j][i]);

	for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++)
		for (i=0;i<pps->tile_inum;i++)
			dev_dbg(isp->dev, "shrk_in_hbgn [%2d][%2d]=%4d shrk_in_hend [%2d][%2d]=%4d\n",
				j, i, pps->shrk_in_hbgn[j][i], j, i, pps->shrk_in_hend[j][i]);

	for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++)
		for (i=0;i<pps->tile_inum;i++)
			dev_dbg(isp->dev, "shrk_out_hbgn[%2d][%2d]=%4d shrk_out_hend[%2d][%2d]=%4d\n",
				j,i, pps->shrk_out_hbgn[j][i], j, i, pps->shrk_out_hend[j][i]);

	for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++) {
		for (i = 0; i < pps->tile_onum[j]; i++)
			dev_dbg(isp->dev, "tile_out_hbgn[%2d][%2d]=%4d tile_out_hend[%2d][%2d]=%4d\n",
				j, i, pps->tile_out_bgn[j][i], j, i, pps->tile_out_end[j][i]);
	}

	dev_dbg(isp->dev, "===================================================\n");
}

static void c4_isp_pps_trans_end(struct c4_isp_resizer *rsz)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;
	u32 ram_depth;
	u32 i;

	for (i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		hsc->dst_bgn[id][i] = hsc->tile_out_bgn[id][i];
		hsc->dst_end[id][i] = hsc->tile_out_end[id][i];
		vsc->dst_bgn[id][i] = vsc->tile_out_bgn[id][i];
		vsc->dst_end[id][i] = vsc->tile_out_end[id][i];
		hsc->src_tot_bgn[id][i] = hsc->tile_in_bgn[i];
		hsc->src_tot_end[id][i] = hsc->tile_in_end[i];
		vsc->src_tot_bgn[id][i] = vsc->tile_in_bgn[i];
		vsc->src_tot_end[id][i] = vsc->tile_in_end[i];

		dev_dbg(rsz->isp->dev, "Rsz%u: idx %u, hsc dst: %u-%u, vsc dst: %u-%u\n",
			rsz->id, i, hsc->dst_bgn[id][i], hsc->dst_end[id][i],
			vsc->dst_bgn[id][i], vsc->dst_end[id][i]);
	}

	for (i = 0; i < 3; i++)
		for (u8 j = i * 32; j < (i + 1) * 32; j++) {
			hsc->tile_alive_num[id][i] |= hsc->tile_alive[id][j] << (j % 32);
			vsc->tile_alive_num[id][i] |= vsc->tile_alive[id][j] << (j % 32);
		}
}

static int c4_isp_calc_opp_tile(struct c4_isp_resizer *rsz,
				struct c4_isp_tile_cfg *tile)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;
	u16 maxlap[4][2] = { { 24, 24 }, { 24, 24 }, { 24, 24 }, { 24, 24 } };
	u32 pre_lap;
	u32 pre_dat;
	u32 pre_fra;
	u32 cur_lap;
	int room;
	u32 i;

	if (!rsz->streaming)
		return 0;

	for (i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		if (tile->ihbgn[i] >= hsc->src_tot_bgn[id][i]) {
			tile->ihbgn[i] = hsc->src_tot_bgn[id][i];
			tile->ohbgn[i] = hsc->src_tot_bgn[id][i];
		}

		if (tile->ihend[i] < hsc->src_tot_end[id][i]) {
			tile->ihend[i] = hsc->src_tot_end[id][i];
			tile->ohend[i] = hsc->src_tot_end[id][i];
		}

		if (tile->ivbgn[i] >= vsc->src_tot_bgn[id][i]) {
			tile->ivbgn[i] = vsc->src_tot_bgn[id][i];
			tile->ovbgn[i] = vsc->src_tot_bgn[id][i];
		}

		if (tile->ivend[i] < vsc->src_tot_end[id][i]) {
			tile->ivend[i] = vsc->src_tot_end[id][i];
			tile->ovend[i] = vsc->src_tot_end[id][i];
		}
	}

	for (i = 0; i < hsc->tile_inum - 1; i++) {
		pre_lap = tile->ihend[i] + 1 - tile->ihbgn[i + 1];
		pre_dat = tile->ihbgn[i + 1] + pre_lap / 2;
		pre_fra = (pre_dat % 32) / 16;

		tile->ohbgn[i + 1] = pre_fra ? pre_dat / 32 + 1 : pre_dat / 32;
		tile->ohbgn[i + 1] *= 32;
		tile->ohend[i] = tile->ohbgn[i + 1] - 1;
		tile->ihend[i] = MAX(tile->ohend[i], tile->ihend[i]);
		tile->ihbgn[i + 1] = MIN(tile->ohbgn[i + 1], tile->ihbgn[i + 1]);
	}

	for (i = 0; i < vsc->tile_inum - 1; i++) {
		pre_lap = tile->ivend[i] + 1 - tile->ivbgn[i + 1];
		pre_dat = tile->ivbgn[i + 1] + pre_lap / 2;
		pre_fra = (pre_dat % 8) / 4;

		tile->ovbgn[i + 1] = pre_fra ? pre_dat / 8 + 1 : pre_dat / 8;
		tile->ovbgn[i + 1] *= 8;
		tile->ovend[i] = tile->ovbgn[i + 1] - 1;
		tile->ivbgn[i + 1] = MIN(tile->ovbgn[i + 1], tile->ivbgn[i + 1]);
		tile->ivend[i] = MAX(tile->ovend[i], tile->ivend[i]);
	}

	for (i = 0; i < hsc->tile_inum - 1; i++) {
		cur_lap = tile->ihend[i] + 1 - tile->ihbgn[i + 1];

		if (cur_lap > maxlap[rsz->id][0] * 2) {
			dev_err(rsz->isp->dev, "Rsz%u: hidx %u, ovlap %u : %u overflow\n",
				rsz->id, i, cur_lap, maxlap[rsz->id][0] * 2);

			return -EINVAL;
		}
	}

	for (i = 0; i < vsc->tile_inum - 1; i++) {
		cur_lap = tile->ivend[i] + 1 - tile->ivbgn[i + 1];

		if (cur_lap > maxlap[rsz->id][1] * 2) {
			dev_err(rsz->isp->dev, "Rsz%u: vidx %u, ovlap %u : %u overflow\n",
				rsz->id, i, cur_lap, maxlap[rsz->id][1] * 2);

			return -EINVAL;
		}
	}

	if (vsc->tile_inum > 1) {
		room = vsc->frm_size -
		       tile->ivend[vsc->tile_inum - 2] - 1 -
		       tile->ovlap[2] - 8;
		if (room < 0) {
			dev_err(rsz->isp->dev, "Rsz%u: bot tile size is small: %d\n",
				rsz->id, room);
			return -EAGAIN;
		}
	}

	if (hsc->tile_inum > 1) {
		room = hsc->frm_size -
		       tile->ihend[hsc->tile_inum - 2] - 1 -
		       tile->ovlap[0] - 16;
		if (room < 0) {
			dev_err(rsz->isp->dev, "Rsz%u: rgt tile size is small: %d\n",
				rsz->id, room);
			return -EFAULT;
		}
	}

	tile->hnum = hsc->tile_inum;
	tile->vnum = vsc->tile_inum;
	tile->mode = ISP_TOP_TILE_CTRL0_TILE_MODE_DYN_COORD;

	return 0;
}

static void c4_isp_cal_core_tile_hsize(struct c4_isp_tile_cfg *core_tile)
{
	u16 halign = 32;
	u16 pre_hsize;
	u16 pre_hnum;
	u16 max_hsize;
	u16 val;

	if (core_tile->mode != ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE)
		return;

	if (core_tile->hsize >= 1920 && core_tile->ihbgn[0] < 512) {
		val = DIV_ROUND_UP(core_tile->hsize, 2);
		core_tile->ihbgn[0] = ALIGN(val, halign);
	}

	pre_hsize = core_tile->hsize_max ? core_tile->hsize_max : core_tile->hsize;
	pre_hnum = (core_tile->hsize - core_tile->ovlap[0] - 1) / core_tile->ihbgn[0];
	pre_hnum += 1;

	if (pre_hnum == 1) {
		max_hsize = MIN(pre_hsize, core_tile->hsize);
		core_tile->ihbgn[0] = MIN(max_hsize, core_tile->ihbgn[0]);
		val = core_tile->ihbgn[0] + core_tile->ovlap[0];
		if (val < core_tile->hsize)
			pre_hnum += 1;
	}

	if (pre_hnum == 2) {
		max_hsize = ALIGN(pre_hsize - core_tile->ovlap[0], halign);
		core_tile->ihbgn[0] = MIN(max_hsize, core_tile->ihbgn[0]);
		val = core_tile->hsize - core_tile->ihbgn[0] + core_tile->ovlap[1];
		if (val > max_hsize)
			pre_hnum += 1;
	}

	if (pre_hnum >= 3) {
		val = pre_hsize - core_tile->ovlap[1] - core_tile->ovlap[0];
		max_hsize = ALIGN(val, halign);
		core_tile->ihbgn[0] = MIN(max_hsize, core_tile->ihbgn[0]);
	}

	core_tile->avg_hsize = core_tile->ihbgn[0];
}

static void c4_isp_cal_core_tile_vsize(struct c4_isp_tile_cfg *core_tile)
{
	u16 valign = 8;
	u16 pre_vsize;
	u16 pre_vnum;
	u16 max_vsize;
	u16 val;

	if (core_tile->mode != ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE)
		return;

	if (core_tile->vsize >= 1080 && core_tile->ivbgn[0] < 320) {
		val = DIV_ROUND_UP(core_tile->vsize, 4);
		core_tile->ivbgn[0] = ALIGN(val, valign);
	}

	pre_vsize = core_tile->vsize_max ? core_tile->vsize_max : core_tile->vsize;
	pre_vnum = (core_tile->vsize - core_tile->ovlap[2] - 1) / core_tile->ivbgn[0];
	pre_vnum += 1;

	if (pre_vnum == 1) {
		max_vsize = MIN(pre_vsize, core_tile->vsize);
		core_tile->ivbgn[0] = MIN(max_vsize, core_tile->ivbgn[0]);
		val = core_tile->ivbgn[0] + core_tile->ovlap[2];
		if (val < core_tile->vsize)
			pre_vnum += 1;
	}

	if (pre_vnum == 2) {
		max_vsize = ALIGN(pre_vsize - core_tile->ovlap[2], valign);
		core_tile->ivbgn[0] = MIN(max_vsize, core_tile->ivbgn[0]);
		val = core_tile->vsize - core_tile->ivbgn[0] + core_tile->ovlap[3];
		if (val > max_vsize)
			pre_vnum += 1;
	}

	if (pre_vnum >= 3) {
		val = core_tile->vsize - core_tile->ovlap[3] - core_tile->ovlap[2];
		max_vsize = ALIGN(val, valign);
		core_tile->ivbgn[0] = MIN(max_vsize, core_tile->ivbgn[0]);
	}

	core_tile->avg_vsize = core_tile->ivbgn[0];
}

void c4_isp_init_core_tile(struct c4_isp_device *isp,
			   struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	core_tile->blank = 2;
	core_tile->hsize = fmt->width;
	core_tile->vsize = fmt->height;
	core_tile->crop_en = ISP_TOP_TILE_CTRL_EXT_CROP_DIS;

	core_tile->ovlap[0] = 80;
	core_tile->ovlap[1] = 80;
	core_tile->ovlap[2] = 36;
	core_tile->ovlap[3] = 36;

	core_tile->mode = ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE;
	core_tile->hnum = 0;
	core_tile->vnum = 0;
	core_tile->vsize_max = 0;

	if (isp->core.cfg_info.work_mode == C4_ISP_OFFHUGE_MODE) {
		core_tile->ihbgn[0] = C4_ISP_CORE_LINE_TILE_SIZE;
		core_tile->ivbgn[0] = fmt->height;
		core_tile->hsize_max = C4_ISP_CORE_LINE_BUFF_MAX;
	} else {
		core_tile->ihbgn[0] = 960;
		core_tile->ivbgn[0] = fmt->height / 4;
		core_tile->hsize_max = C4_ISP_TILE_HSIZE_MAX;
	}

	c4_isp_cal_core_tile_hsize(core_tile);
	c4_isp_cal_core_tile_vsize(core_tile);
}

void c4_isp_init_opp_tile(struct c4_isp_device *isp,
			  struct c4_isp_tile_cfg *opp_tile)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	memset(opp_tile, 0, sizeof(*opp_tile));

	opp_tile->mode = ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE;

	for (unsigned int i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		opp_tile->ihbgn[i] = 0xffff;
		opp_tile->ihend[i] = 0;
		opp_tile->ivbgn[i] = 0xffff;
		opp_tile->ivend[i] = 0;
	};

	opp_tile->hnum = 1;
	opp_tile->vnum = 1;
	opp_tile->ovlap[0] = core_tile->ovlap[0];
	opp_tile->ovlap[1] = core_tile->ovlap[1];
	opp_tile->ovlap[2] = core_tile->ovlap[2];
	opp_tile->ovlap[3] = core_tile->ovlap[3];
}

void c4_isp_get_tile_info(struct c4_isp_device *isp,
			  struct c4_isp_tile_info *tile_info)
{
	unsigned int i;
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	if (core_tile->mode == ISP_TOP_TILE_CTRL0_TILE_MODE_SCANLINE) {
		tile_info->hnum = 1;
		tile_info->vnum = 1;
		tile_info->bndry[3] = 1;
		tile_info->bndry[2] = 1;
		tile_info->bndry[1] = 1;
		tile_info->bndry[0] = 1;
		tile_info->h_st = 0;
		tile_info->v_st = 0;
		tile_info->h_ed = core_tile->hsize - 1;
		tile_info->v_ed = core_tile->vsize - 1;
		tile_info->max_hsize = core_tile->hsize;
		tile_info->max_vsize = core_tile->vsize;
		tile_info->lap_align[0] = 4;
		tile_info->lap_align[1] = 4;
		tile_info->lap_align[2] = 4;
		tile_info->lap_align[3] = 4;
	} else if (core_tile->mode == ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE) {
		tile_info->hnum = (core_tile->hsize - core_tile->ovlap[0] - 1) / core_tile->ihbgn[0] + 1;
		tile_info->vnum = (core_tile->vsize - core_tile->ovlap[2] - 1) / core_tile->ivbgn[0] + 1;
		tile_info->bndry[3] = tile_info->vidx ? 0 : 1;
		tile_info->bndry[2] = tile_info->vidx == (tile_info->vnum - 1) ? 1 : 0;
		tile_info->bndry[1] = tile_info->hidx ? 0 : 1;
		tile_info->bndry[0] = tile_info->hidx == (tile_info->hnum - 1) ? 1 : 0;
		tile_info->h_st = tile_info->bndry[1] ? 0 :
				  tile_info->hidx * core_tile->ihbgn[0] - core_tile->ovlap[1];
		tile_info->v_st = tile_info->bndry[3] ? 0 :
				  tile_info->vidx * core_tile->ivbgn[0] - core_tile->ovlap[3];
		tile_info->h_ed = tile_info->bndry[0] ? core_tile->hsize - 1 :
				  (tile_info->hidx + 1) * core_tile->ihbgn[0] + core_tile->ovlap[0] - 1;
		tile_info->v_ed = tile_info->bndry[2] ? core_tile->vsize - 1 :
				  (tile_info->vidx + 1) * core_tile->ivbgn[0] + core_tile->ovlap[2] - 1;
		tile_info->max_hsize = core_tile->hsize +
				   (tile_info->hnum - 1) * (core_tile->ovlap[1] + core_tile->ovlap[0]);
		tile_info->max_vsize = core_tile->vsize +
				   (tile_info->vnum - 1) * (core_tile->ovlap[3] + core_tile->ovlap[2]);
		tile_info->lap_align[0] = tile_info->hnum > 1 ? (core_tile->ovlap[0] % 4) == 0 ? 4 : 2 : 0;
		tile_info->lap_align[1] = tile_info->hnum > 1 ? (core_tile->ovlap[1] % 4) == 0 ? 4 : 2 : 0;
		tile_info->lap_align[2] = tile_info->vnum > 1 ? (core_tile->ovlap[2] % 4) == 0 ? 4 : 2 : 0;
		tile_info->lap_align[3] = tile_info->vnum > 1 ? (core_tile->ovlap[3] % 4) == 0 ? 4 : 2 : 0;
	} else if (core_tile->mode == ISP_TOP_TILE_CTRL0_TILE_MODE_DYN_COORD) {
		for (i = 0; i < 8; i++) {
			if (core_tile->ohend[i] >= core_tile->hsize - 1 &&
			    tile_info->hnum == 0)
				tile_info->hnum = i + 1;

			if (core_tile->ovend[i] >= core_tile->vsize - 1 &&
			    tile_info->vnum == 0)
				tile_info->vnum = i + 1;
		}

		tile_info->bndry[3] = tile_info->vidx ? 0 : 1;
		tile_info->bndry[2] = tile_info->vidx == (tile_info->vnum - 1) ? 1 : 0;
		tile_info->bndry[1] = tile_info->hidx ? 0 : 1;
		tile_info->bndry[0] = tile_info->hidx == (tile_info->hnum - 1) ? 1 : 0;
		tile_info->h_st = tile_info->bndry[1] ? 0 : core_tile->ihbgn[tile_info->hidx];
		tile_info->v_st = tile_info->bndry[3] ? 0 : core_tile->ivbgn[tile_info->vidx];
		tile_info->h_ed = tile_info->bndry[0] ? core_tile->hsize - 1 :
				  core_tile->ihend[tile_info->hidx];
		tile_info->v_ed = tile_info->bndry[2] ? core_tile->vsize - 1 :
				  core_tile->ivend[tile_info->vidx];
		tile_info->max_hsize = core_tile->hsize +
				   (tile_info->hnum - 1) * (core_tile->ovlap[1] + core_tile->ovlap[0]);
		tile_info->max_vsize = core_tile->vsize +
				   (tile_info->vnum - 1) * (core_tile->ovlap[3] + core_tile->ovlap[2]);
		tile_info->lap_align[0] = tile_info->hnum > 1 ? 4 : 0;
		for (i = 0; i < tile_info->hnum - 1; i++)
			if ((core_tile->ihend[i] - core_tile->ohend[i]) % 4 != 0) {
				tile_info->lap_align[0] = 2;
				break;
			}

		tile_info->lap_align[1] = tile_info->hnum > 1 ? 4 : 0;
		for (i = 1; i < tile_info->hnum; i++)
			if ((core_tile->ohbgn[i] - core_tile->ihbgn[i]) % 4 != 0) {
				tile_info->lap_align[1] = 2;
				break;
			}

		tile_info->lap_align[2] = tile_info->vnum > 1 ? 4 : 0;
		for (i = 0; i < tile_info->vnum - 1; i++)
			if ((core_tile->ivend[i] - core_tile->ovend[i]) % 4 != 0) {
				tile_info->lap_align[2] = 2;
				break;
			}

		tile_info->lap_align[3] = tile_info->vnum > 1 ? 4 : 0;
		for (i = 1; i < tile_info->vnum; i++)
			if ((core_tile->ovbgn[i] - core_tile->ivbgn[i]) % 4 != 0) {
				tile_info->lap_align[3] = 2;
				break;
			}
	} else {
		dev_err(isp->dev, "Invalid tile mode: %u\n", core_tile->mode);
		return;
	}

	dev_dbg(isp->dev, "Tile mode %u info: hnum %u, vnum %u, bndry[%u, %u, %u, %u]\n"
		"h_st %u, v_st %u, h_ed %u, v_ed %u, hsize %u, vsize %u\n",
		core_tile->mode, tile_info->hnum, tile_info->vnum, tile_info->bndry[0],
		tile_info->bndry[1], tile_info->bndry[2], tile_info->bndry[3],
		tile_info->h_st, tile_info->v_st, tile_info->h_ed, tile_info->v_ed,
		tile_info->max_hsize, tile_info->max_vsize);
}

int c4_isp_calc_dyn_core_tile(struct c4_isp_device *isp,
			      struct c4_isp_tile_cfg *opp_tile)
{
	int val;
	unsigned int i;
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	core_tile->mode = opp_tile->mode;
	core_tile->hnum = opp_tile->hnum;
	core_tile->vnum = opp_tile->vnum;

	for (i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		val = opp_tile->ihbgn[i] - core_tile->ovlap[1];
		core_tile->ihbgn[i] = MAX(val, 0);

		val = opp_tile->ihend[i] + core_tile->ovlap[0];
		core_tile->ihend[i] = MIN(val, core_tile->hsize - 1);

		val = opp_tile->ivbgn[i] - core_tile->ovlap[3];
		core_tile->ivbgn[i] = MAX(val, 0);

		val = opp_tile->ivend[i] + core_tile->ovlap[2];
		core_tile->ivend[i] = MIN(val, core_tile->vsize - 1);

		core_tile->ihbgn[i] = core_tile->ihbgn[i] / 2 * 2;
		core_tile->ihend[i] = core_tile->ihend[i] / 2 * 2 + 1;
		core_tile->ivbgn[i] = core_tile->ivbgn[i] / 2 * 2;
		core_tile->ivend[i] = core_tile->ivend[i] / 2 * 2 + 1;

		core_tile->ohbgn[i] = opp_tile->ohbgn[i];
		core_tile->ohend[i] = opp_tile->ohend[i];
		core_tile->ovbgn[i] = opp_tile->ovbgn[i];
		core_tile->ovend[i] = opp_tile->ovend[i];

		dev_dbg(isp->dev, "Tile dyn idx %u, in: %u-%u-%u-%u, out: %u-%u-%u-%u\n", i,
			core_tile->ihbgn[i], core_tile->ihend[i], core_tile->ivbgn[i], core_tile->ivend[i],
			core_tile->ohbgn[i], core_tile->ohend[i], core_tile->ovbgn[i], core_tile->ovend[i]);
	}

	dev_dbg(isp->dev, "Tile dyn ovlp: [%u, %u, %u, %u], hnum %u, vnum %u\n",
		 core_tile->ovlap[0], core_tile->ovlap[1],
		 core_tile->ovlap[2], core_tile->ovlap[3],
		 core_tile->hnum, core_tile->vnum);

	for (i = 0; i < opp_tile->hnum - 1; i++) {
		val = core_tile->hsize_max ? core_tile->hsize_max : core_tile->hsize;
		if (core_tile->ihend[i] - core_tile->ihbgn[i] > val) {
			dev_err(isp->dev, "Tile %u: [%u, %u] hsize > %d\n",
				i, core_tile->ihend[i], core_tile->ihbgn[i], val);
			return -EFAULT;
		}

		if (core_tile->ohbgn[i + 1] != core_tile->ohend[i] + 1) {
			dev_err(isp->dev, "Tile %u: h [%u, %u] active isn't align\n",
				i, core_tile->ohbgn[i + 1], core_tile->ohend[i] + 1);
			return -EINVAL;
		}
	}

	if (core_tile->ihbgn[0] != core_tile->ohbgn[0] ||
	    core_tile->ihbgn[0] != 0 ||
	    core_tile->ivbgn[0] != core_tile->ovbgn[0] ||
	    core_tile->ivbgn[0] != 0) {
		dev_err(isp->dev, "Tile [0, 0]: [%u, %u, %u, %u] overflow\n",
			core_tile->ihbgn[0], core_tile->ohbgn[0],
			core_tile->ivbgn[0], core_tile->ovbgn[0]);
		return -EINVAL;
	}

	if (core_tile->ihend[opp_tile->hnum - 1] != core_tile->ohend[opp_tile->hnum - 1] ||
	    core_tile->ihend[opp_tile->hnum - 1] != core_tile->hsize - 1 ||
	    core_tile->ivend[opp_tile->vnum - 1] != core_tile->ovend[opp_tile->vnum - 1] ||
	    core_tile->ivend[opp_tile->vnum - 1] != core_tile->vsize - 1) {
		dev_err(isp->dev, "Tile [%u, %u]: [%u, %u, %u, %u] overflow\n",
			opp_tile->hnum - 1, opp_tile->vnum - 1,
			core_tile->ihend[opp_tile->hnum - 1],
			core_tile->ohend[opp_tile->hnum - 1],
			core_tile->ivend[opp_tile->vnum - 1],
			core_tile->ovend[opp_tile->vnum - 1]);
		return -EINVAL;
	}

	for (i = 0; i < opp_tile->vnum - 1; i++) {
		val = core_tile->vsize_max ? core_tile->vsize_max : core_tile->vsize;
		if (core_tile->ivend[i] - core_tile->ivbgn[i] > val) {
			dev_err(isp->dev, "Tile %u: [%u, %u] vsize > %d\n",
				i, core_tile->ivend[i], core_tile->ivbgn[i], val);
			return -EAGAIN;
		}

		if (core_tile->ovbgn[i + 1] != core_tile->ovend[i] + 1) {
			dev_err(isp->dev, "Tile %u: v [%u, %u] active isn't align\n",
				i, core_tile->ovbgn[i + 1], core_tile->ovend[i] + 1);
			return -EINVAL;
		}
	}

	return 0;
}

void c4_isp_calc_avg_core_tile(struct c4_isp_device *isp,
			       struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;
	u32 act_hsize = core_tile->ihbgn[0];
	u32 act_vsize = core_tile->ivbgn[0];

	if (core_tile->mode != ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE &&
	    core_tile->mode != ISP_TOP_TILE_CTRL0_TILE_MODE_DYN_SIZE)
		return;

	for (unsigned int i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		if (core_tile->mode == ISP_TOP_TILE_CTRL0_TILE_MODE_DYN_SIZE) {
			act_hsize = core_tile->ihbgn[i];
			act_vsize = core_tile->ivbgn[i];
		}

		core_tile->ohbgn[i] = i == 0 ? 0 : core_tile->ohend[i - 1] + 1;
		core_tile->ovbgn[i] = i == 0 ? 0 : core_tile->ovend[i - 1] + 1;
		core_tile->ohend[i] = core_tile->ohbgn[i] + act_hsize - 1;
		core_tile->ovend[i] = core_tile->ovbgn[i] + act_vsize - 1;

		core_tile->ihbgn[i] = i == 0 ? 0 : core_tile->ohbgn[i] - core_tile->ovlap[1];
		core_tile->ivbgn[i] = i == 0 ? 0 : core_tile->ovbgn[i] - core_tile->ovlap[3];
		core_tile->ihend[i] = core_tile->ohend[i] + core_tile->ovlap[0];
		core_tile->ivend[i] = core_tile->ovend[i] + core_tile->ovlap[2];

		if (core_tile->ohbgn[i] <= core_tile->ovlap[1])
			core_tile->ihbgn[i] = 0;

		if (core_tile->ovbgn[i] <= core_tile->ovlap[3])
			core_tile->ivbgn[i] = 0;

		if (core_tile->ihend[i] >= fmt->width - 1) {
			core_tile->ihend[i] = fmt->width - 1;
			core_tile->ohend[i] = fmt->width - 1;
		}

		if (core_tile->ivend[i] >= fmt->height - 1) {
			core_tile->ivend[i] = fmt->height - 1;
			core_tile->ovend[i] = fmt->height - 1;
		}

		dev_dbg(isp->dev, "Tile calc index %u, in: %u-%u-%u-%u, out: %u-%u-%u-%u\n", i,
			core_tile->ihbgn[i], core_tile->ihend[i], core_tile->ivbgn[i], core_tile->ivend[i],
			core_tile->ohbgn[i], core_tile->ohend[i], core_tile->ovbgn[i], core_tile->ovend[i]);
	}

	dev_dbg(isp->dev, "Tile calc overlap: [%u, %u, %u, %u]\n",
		 core_tile->ovlap[0], core_tile->ovlap[1],
		 core_tile->ovlap[2], core_tile->ovlap[3]);

	core_tile->mode = ISP_TOP_TILE_CTRL0_TILE_MODE_DYN_COORD;
}

u32 c4_isp_calc_max_tile_hsize(struct c4_isp_device *isp)
{
	struct c4_isp_tile_info tile_info = { 0 };
	u32 max_tile_hsize = 0;
	u32 tile_hsize_align;

	for (u32 i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		tile_info.hidx = i;
		c4_isp_get_tile_info(isp, &tile_info);

		tile_hsize_align = ALIGN(tile_info.h_ed + 1, 32) -
				   ALIGN(tile_info.h_st, 32);
		max_tile_hsize = max_tile_hsize >= tile_hsize_align ?
				 max_tile_hsize : tile_hsize_align;
	}

	return max_tile_hsize;
}

static void c4_isp_calc_pps_tile(struct c4_isp_device *isp)
{
	struct c4_isp_resizer *rsz;
	u32 i;

	for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
		rsz = &isp->resizers[i];

		rsz->hsc->tile_align_num[i] = 2;
		rsz->vsc->tile_align_num[i] = 2;
	}

	c4_isp_pps_calc_act(isp->resizers, &isp->hsc, C4_ISP_HV_MODE_HORIZONTAL);
	c4_isp_pps_calc_log(isp, &isp->hsc);

	c4_isp_pps_calc_act(isp->resizers, &isp->vsc, C4_ISP_HV_MODE_VERTICAL);
	c4_isp_pps_calc_log(isp, &isp->vsc);

	for (i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++)
		c4_isp_pps_trans_end(&isp->resizers[i]);
}

int c4_isp_calc_sys_tile(struct c4_isp_device *isp)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;
	struct c4_isp_tile_cfg opp_tile;
	u16 hsc_tile_ovlp = 16;
	u16 vsc_tile_ovlp = 8;
	u16 pre_hlmt;
	u16 pre_vlmt;
	u16 pre_vmin;
	u16 pre_hmin;
	u16 pre_vsize;
	u16 pre_hsize;
	u32 i, j;
	int ret;

	pre_hlmt = core_tile->hsize_max - core_tile->ovlap[0] - 16;
	pre_hlmt = MIN(core_tile->avg_hsize, pre_hlmt);
	pre_hlmt = ALIGN(pre_hlmt, 32);

	pre_vlmt = core_tile->vsize_max ? core_tile->vsize_max : core_tile->vsize;
	pre_vlmt = MIN(core_tile->avg_vsize, pre_vlmt);
	pre_vlmt = ALIGN(pre_vlmt, 4);

	pre_vmin = MAX(64, core_tile->vsize / 8);
	pre_vmin = ALIGN_DOWN(pre_vmin, 4);

	pre_hmin = MAX(128, core_tile->hsize / 8);
	pre_hmin = ALIGN_DOWN(pre_hmin, 32);

	pre_vsize = MIN(pre_vlmt, core_tile->vsize);
	pre_vsize = MAX(pre_vmin, pre_vsize);

	pre_hsize = MIN(pre_hlmt, core_tile->hsize);
	pre_hsize = MAX(pre_hmin, pre_hsize);

	if (pre_vsize < pre_vmin || pre_hsize < pre_hmin) {
		dev_err(isp->dev, "Error size: %u-%u-%u-%u\n",
			pre_vsize, pre_vmin, pre_hsize, pre_hmin);
		return -EINVAL;
	}

	isp->hsc.frm_size = core_tile->hsize;
	isp->vsc.frm_size = core_tile->vsize;

	for (i = 0; i < 34; i++) {
		isp->hsc.tile_size = pre_hsize + hsc_tile_ovlp * 2;
		isp->vsc.tile_size = pre_vsize + vsc_tile_ovlp * 2;

		c4_isp_calc_pps_tile(isp);

		c4_isp_init_opp_tile(isp, &opp_tile);

		for (j = C4_ISP_RSZ_0; j < C4_ISP_RSZ_MAX; j++) {
			ret = c4_isp_calc_opp_tile(&isp->resizers[j], &opp_tile);
			if (ret)
				break;
		}

		if (j == C4_ISP_RSZ_MAX && !ret)
			ret = c4_isp_calc_dyn_core_tile(isp, &opp_tile);

		if (ret == -EFAULT) {
			pre_hsize -= 32;
			j = C4_ISP_RSZ_0;
			continue;
		}

		if (ret == -EAGAIN) {
			pre_vsize -= 4;
			j = C4_ISP_RSZ_0;
			continue;
		}

		if (ret == -EINVAL) {
			dev_info(isp->dev, "Failed to calc opp tile: %u\n", j);
			break;
		}

		if (j == C4_ISP_RSZ_MAX && !ret) {
			dev_info(isp->dev, "Success to calc sys tile\n");
			break;
		}
	}

	return ret;
}

void c4_isp_cfg_sys_tile(struct c4_isp_device *isp)
{
	struct c4_isp_resizer *rsz;

	c4_isp_febe_cfg_tile_coord(isp);

	for (u32 i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
		rsz = &isp->resizers[i];

		if (rsz->streaming)
			c4_isp_disp_cfg_tile(rsz);
	}
}

void c4_isp_calc_hwlk_info(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_core_cfg_info *cfg_info = &isp->core.cfg_info;
	struct c4_isp_hwlink_info *hwlk = &isp->hwlk;
	struct c4_isp_tile_info tinfo = { 0 };
	u16 tile0_vsize = 0;
	u16 tile_vsizex2;
	u16 fe_buf_size;
	u16 frm_vsize_t;
	u16 tile_rtnr_buf_size;
	u16 tile_yuvtnr_buf_size;

	for (tinfo.vidx = 0; tinfo.vidx < isp->core_tile.vnum; tinfo.vidx++) {
		c4_isp_get_tile_info(isp, &tinfo);
		if (tile0_vsize < tinfo.v_ed - tinfo.v_st + 1)
			tile0_vsize = tinfo.v_ed - tinfo.v_st + 1;
	}

	tile_vsizex2 = (tile0_vsize * 2 / 64 + 1) * 64;

	if (cfg_info->rawtnr_en)
		fe_buf_size = fmt->height + tile_vsizex2;
	else
		fe_buf_size = tile_vsizex2;

	frm_vsize_t = tile0_vsize * 2 > fmt->height ? tile0_vsize * 2 : fmt->height;

	dev_info(isp->dev, "tile0_vsize %u, fe_buf_size %u, frm_vsize_t: %u\n",
		 tile0_vsize, fe_buf_size, frm_vsize_t);

	tile_rtnr_buf_size = fmt->height + tile0_vsize + 32;
	tile_yuvtnr_buf_size = fmt->height + tile0_vsize + 32;

	hwlk->tile0_vsize = tile0_vsize;
	hwlk->fe_buf_size = ALIGN(fe_buf_size, 8) + 8;
	hwlk->frm_vsize_t = ALIGN(frm_vsize_t, 8) + 8;
	hwlk->tile_rtnr_buf_size = ALIGN(tile_rtnr_buf_size, 8) + 8;
	hwlk->tile_yuvtnr_buf_size = ALIGN(tile_yuvtnr_buf_size, 8) + 8;
	hwlk->mipi_buf_size = ALIGN(C4_ISP_HDR_HWLK_LDF_VSIZE, 8) + 8;
	hwlk->tile_vsizex2 = tile_vsizex2;
	hwlk->tile_buf_vsize = tile_vsizex2 + hwlk->mipi_buf_size;

	dev_info(isp->dev, "tile_vsizex2 %u, fe_buf_size %u, frm_vsize_t %u, tile_buf_vsize %u\n",
		 hwlk->tile_vsizex2, hwlk->fe_buf_size, hwlk->frm_vsize_t, hwlk->tile_buf_vsize);
}
