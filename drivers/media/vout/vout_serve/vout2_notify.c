// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

/* Linux Headers */
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/err.h>

/* Amlogic Headers */
#include <linux/amlogic/media/vout/vout_notify.h>

/* Local Headers */
#include "vout_func.h"

static BLOCKING_NOTIFIER_HEAD(vout2_notifier_list);

/**
 *	vout_register_client - register a client notifier
 *	@nb: notifier block to callback on events
 */
int vout2_register_client(struct notifier_block *nb)
{
	return blocking_notifier_chain_register(&vout2_notifier_list, nb);
}
EXPORT_SYMBOL(vout2_register_client);

/**
 *	vout_unregister_client - unregister a client notifier
 *	@nb: notifier block to callback on events
 */
int vout2_unregister_client(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&vout2_notifier_list, nb);
}
EXPORT_SYMBOL(vout2_unregister_client);

/**
 * vout_notifier_call_chain - notify clients of fb_events
 *
 */
int vout2_notifier_call_chain(unsigned long val, void *v)
{
	return blocking_notifier_call_chain(&vout2_notifier_list, val, v);
}
EXPORT_SYMBOL_GPL(vout2_notifier_call_chain);

/*
 *interface export to client who want to get current vinfo.
 */
struct vinfo_s *get_current_vinfo2(void)
{
	struct vinfo_s *vinfo = NULL;
	struct vout_module_s *p_module = NULL;
	void *data;

	p_module = vout_func_get_vout_module();
	if (!IS_ERR_OR_NULL(p_module->curr_vout_server[VOUT_VIU1])) {
		data = p_module->curr_vout_server[VOUT_VIU1]->data;
		if (p_module->curr_vout_server[VOUT_VIU1]->op.get_vinfo)
			vinfo = p_module->curr_vout_server[VOUT_VIU1]->op.get_vinfo(data);
	}
	if (!vinfo) /* avoid crash mistake */
		vinfo = get_invalid_vinfo(2, p_module->init_flag[VOUT_VIU1]);

	return vinfo;
}
EXPORT_SYMBOL(get_current_vinfo2);

/*
 *interface export to client who want to notify about source fr_policy.
 */

int vout2_suspend(void)
{
	return vout_func_vout_suspend(2);
}
EXPORT_SYMBOL(vout2_suspend);

int vout2_resume(void)
{
	return vout_func_vout_resume(2);
}
EXPORT_SYMBOL(vout2_resume);

/*
 *interface export to client who want to shutdown.
 */
int vout2_shutdown(void)
{
	return vout_func_vout_shutdown(2);
}
EXPORT_SYMBOL(vout2_shutdown);

/*
 *here we offer two functions to get and register vout module server
 *vout module server will set and store tvmode attributes for vout encoder
 *we can ensure TVMODE SET MODULE independent with these two function.
 */

int vout2_register_server(struct vout_server_s *mem_server)
{
	return vout_func_vout_register_server(2, mem_server);
}
EXPORT_SYMBOL(vout2_register_server);

int vout2_unregister_server(struct vout_server_s *mem_server)
{
	return vout_func_vout_unregister_server(2, mem_server);
}
EXPORT_SYMBOL(vout2_unregister_server);
