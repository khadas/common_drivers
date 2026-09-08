/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPSS_FRC_GAME_H__
#define __DPSS_FRC_GAME_H__

bool check_need_do_game_frc(struct vframe_s *vf);
bool vdin_check_need_do_game_frc(struct vdin_dpss_game_frc_s *parm);

int config_game_frc_param(struct dpss_init_parm *parm, bool enable);
void dpss_game_frc_lock(struct dpss_init_parm *parm);

void dpss_frc_game_cfg(struct PRM_DPSS_TOP *prm_top, struct PRM_DPSS_DAE *prm_dae);
void dpss_frc_game_post_cfg(struct PRM_DPSS_TOP *prm_top, struct PRM_DPSS_DAE *prm_dae);
void hw_dpss_dpe_game_info_cfg(struct PRM_DPSS_TOP *prm_top, bool obuf_rdy);

int pvpp_display_frc_game(struct vframe_s *vfm,
	struct pvpp_dis_frc_para_in_s *in_para, void *out_para);

void pre_vs_game(void);
void display_game(void);
void dae0_game(void);

void venc_vrr_vdin(void);
void vsync_signal_to_game_frc(void);

int dpss_get_game_lock_st(struct dpss_status *state);

#endif /* __DPSS_FRC_GAME_H__ */
