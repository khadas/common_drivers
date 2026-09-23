// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/amlogic/gki_module.h>
#include <linux/timer.h>
#include <linux/amlogic/aml_mbox.h>
#include <linux/of_platform.h>
#include <linux/amlogic/aml_aocpu_monitor.h>

static int send_message_to_aocpu(struct mbox_chan *chan, unsigned int *cmd, unsigned int size)
{
	unsigned int msg = 0;

	aml_mbox_transfer_data(chan, MBOX_CMD_SEND_ARM_ALIVE_MSG,
				cmd, size, &msg, sizeof(msg), MBOX_SYNC);

	return (msg == 1) ? 0 : -EIO;
}

static int enable_aocpu_monitor_func(struct aocpu_work_data *data)
{
	if (!data)
		return -EINVAL;

	data->alive_check_cmd[0] = ARM_ALIVE_CHECK_EN;
	data->alive_check_cmd[1] = 0;

	if (send_message_to_aocpu(data->mbox_chan, data->alive_check_cmd,
				sizeof(data->alive_check_cmd)) < 0) {
		pr_err("fail to enable aocpu monitor!\n");
			return -EIO;
	}

	data->alive_check_cmd[0] = ARM_ALIVE_CHECK_TIMESET;
	data->alive_check_cmd[1] = AOCPU_TIMEOUT;
	send_message_to_aocpu(data->mbox_chan, data->alive_check_cmd,
				sizeof(data->alive_check_cmd));

	data->enabled = true;
	pr_info("enable aocpu monitor!\n");

	return 0;
}

static void do_aocpu_ping_work(struct kthread_work *work)
{
	struct aocpu_work_data *data = container_of(work, struct aocpu_work_data, monitor_work);

	if (data->enabled) {
		data->alive_check_cmd[0] = ARM_ALIVE_CHECK_TICK;
		data->alive_check_cmd[1] = 0;
		send_message_to_aocpu(data->mbox_chan, data->alive_check_cmd,
					sizeof(data->alive_check_cmd));
	}
}

static void aocpu_timer_work(struct timer_list *timer)
{
	struct aocpu_work_data *data = from_timer(data, timer, aocpu_timer);

	if (data->enabled) {
		kthread_queue_work(&data->monitor_worker, &data->monitor_work);
		mod_timer(&data->aocpu_timer, jiffies + msecs_to_jiffies(4000));
	}
}

static int aocpu_monitor_probe(struct platform_device *pdev)
{
	struct aocpu_work_data *data;
	struct mbox_chan *chan;
	int ret;

	chan = aml_mbox_request_channel_byidx(&pdev->dev, 0);

	if (IS_ERR(chan)) {
		ret = PTR_ERR(chan);
		dev_err(&pdev->dev, "request mbox channel failed: %d\n", ret);
		return ret;
	}
	if (!chan) {
		dev_err(&pdev->dev, "mbox channel not available\n");
		return -ENODEV;
	}

	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data) {
		mbox_free_channel(chan);
		return -ENOMEM;
	}

	data->mbox_chan = chan;
	platform_set_drvdata(pdev, data);

	kthread_init_worker(&data->monitor_worker);
	data->monitor_task = kthread_run(kthread_worker_fn,
					&data->monitor_worker, "aocpu_monitor_thread");

	if (IS_ERR(data->monitor_task)) {
		mbox_free_channel(chan);
		return PTR_ERR(data->monitor_task);
	}

	{
		struct sched_param param = { .sched_priority = MAX_RT_PRIO - 99 };

		sched_setscheduler(data->monitor_task, SCHED_FIFO, &param);
	}

	kthread_init_work(&data->monitor_work, do_aocpu_ping_work);
	timer_setup(&data->aocpu_timer, aocpu_timer_work, 0);

	ret = enable_aocpu_monitor_func(data);
	if (ret) {
		timer_shutdown_sync(&data->aocpu_timer);
		kthread_stop(data->monitor_task);
		mbox_free_channel(chan);
		return ret;
	}

	mod_timer(&data->aocpu_timer, jiffies + msecs_to_jiffies(250));

	return 0;
}

static int aocpu_monitor_suspend(struct device *dev)
{
	struct aocpu_work_data *data = dev_get_drvdata(dev);

	if (data && data->enabled) {
		data->enabled = false;
		timer_shutdown_sync(&data->aocpu_timer);
		kthread_cancel_work_sync(&data->monitor_work);

		data->alive_check_cmd[0] = ARM_ALIVE_CHECK_DIS;
		data->alive_check_cmd[1] = 0;
		if (send_message_to_aocpu(data->mbox_chan, data->alive_check_cmd,
					sizeof(data->alive_check_cmd)) < 0)
			dev_err(dev, "fail to stop bl30 timer\n");
	}

	return 0;
}

static int aocpu_monitor_resume(struct device *dev)
{
	struct aocpu_work_data *data = dev_get_drvdata(dev);

	if (data && !data->enabled) {
		if (!enable_aocpu_monitor_func(data)) {
			timer_setup(&data->aocpu_timer, aocpu_timer_work, 0);
			mod_timer(&data->aocpu_timer, jiffies + msecs_to_jiffies(250));
		} else {
			dev_err(dev, "fail to enable aocpu monitor on resume\n");
		}
	}

	return 0;
}

static const struct dev_pm_ops aocpu_monitor_dev_pm_ops = {
	SYSTEM_SLEEP_PM_OPS(aocpu_monitor_suspend, aocpu_monitor_resume)
//	RUNTIME_PM_OPS(aocpu_monitor_suspend, aocpu_monitor_resume, NULL)
};

#ifdef CONFIG_OF
static const struct of_device_id aocpu_monitor_match[] = {
	{
		.compatible = "amlogic, aocpu_monitor",
	},
	{}
};
#endif

static struct platform_driver aocpu_monitor_driver = {
	.driver = {
		.name  = "aocpu_monitor",
		.pm = pm_ptr(&aocpu_monitor_dev_pm_ops),
		.owner = THIS_MODULE,
	#ifdef CONFIG_OF
		.of_match_table = aocpu_monitor_match,
	#endif
	},
	.probe = aocpu_monitor_probe,
};

int aocpu_monitor_init(void)
{
	int ret = 0;

	ret = platform_driver_register(&aocpu_monitor_driver);

	return ret;
}
