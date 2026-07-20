//#define DEBUG

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/gpio.h>
#include <linux/of_platform.h>
#include <linux/of_gpio.h>
#include <linux/slab.h>
#include <linux/workqueue.h>
#include <linux/module.h>
#include <linux/device.h>
#include <asm/io.h>
#include <linux/uaccess.h>
#include <linux/fs.h>
#include <linux/timer.h>
#include <linux/jiffies.h>

static struct timer_list mytimer;
static unsigned int hw_margin = 3;
static int tps3851_input_pin;
static unsigned int tps3851_enable = 1;
static struct class *tps3851_class = NULL;

static void time_pre(struct timer_list *timer)
{
	static unsigned int flag = 0;
	flag = !flag;
	gpio_direction_output(tps3851_input_pin, flag);

	if (tps3851_enable) {
		mod_timer(&mytimer, jiffies + hw_margin * HZ / 1000);
	}
}

static ssize_t show_enable(const struct class *cls,
			   const struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", tps3851_enable);
}

static ssize_t store_enable(const struct class *cls,
			    const struct class_attribute *attr,
			    const char *buf, size_t count)
{
	int enable;

	if (kstrtoint(buf, 0, &enable)) {
		printk("tps3851_enable error\n");
		return -EINVAL;
	}
	printk("tps3851_enable=%d\n", enable);
	tps3851_enable = enable;
	return count;
}

static ssize_t store_pin_out(const struct class *cls,
			     const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	int enable;

	if (kstrtoint(buf, 0, &enable)) {
		printk("tps3851_pin_out error\n");
		return -EINVAL;
	}
	printk("tps3851_pin_out=%d\n", enable);
	gpio_direction_output(tps3851_input_pin, enable);
	return count;
}

static struct class_attribute tps3851_attrs[] = {
	__ATTR(enable, 0644, show_enable, store_enable),
	__ATTR(pin_out, 0644, NULL, store_pin_out),
};

static void create_tps3851_attrs(void)
{
	int i;

	printk("%s\n", __func__);
	tps3851_class = class_create("tps3851");
	if (IS_ERR(tps3851_class)) {
		pr_err("create tps3851_class debug class fail\n");
		return;
	}
	for (i = 0; i < ARRAY_SIZE(tps3851_attrs); i++) {
		if (class_create_file(tps3851_class, &tps3851_attrs[i]))
			pr_err("create tps3851 attribute %s fail\n",
			       tps3851_attrs[i].attr.name);
	}
}

static void destroy_tps3851_attrs(void)
{
	int i;

	if (tps3851_class) {
		for (i = 0; i < ARRAY_SIZE(tps3851_attrs); i++)
			class_remove_file(tps3851_class, &tps3851_attrs[i]);
		class_destroy(tps3851_class);
		tps3851_class = NULL;
	}
}

static int wdt_probe(struct platform_device *pdev)
{
	int ret;

	printk("hw_wdt enter probe\n");

	ret = of_property_read_u32(pdev->dev.of_node, "hw_margin_ms", &hw_margin);
	if (ret) {
		dev_err(&pdev->dev, "failed to get hw_margin_ms\n");
		return ret;
	}

	tps3851_input_pin = of_get_named_gpio(pdev->dev.of_node, "hw-gpios", 0);
	if (!gpio_is_valid(tps3851_input_pin)) {
		dev_err(&pdev->dev, "invalid hw-gpios\n");
		return -EINVAL;
	}
	printk("hlm hw-gpios: %d\n", tps3851_input_pin);

	ret = gpio_request(tps3851_input_pin, "tps3851");
	if (ret) {
		dev_err(&pdev->dev, "gpio_request failed\n");
		return ret;
	}
	gpio_direction_output(tps3851_input_pin, 0);

	timer_setup(&mytimer, time_pre, 0);
	mod_timer(&mytimer, jiffies + hw_margin * HZ / 1000);

	create_tps3851_attrs();

	return 0;
}

static void wdt_remove(struct platform_device *pdev)
{
	if (timer_pending(&mytimer))
		del_timer_sync(&mytimer);

	gpio_free(tps3851_input_pin);

	destroy_tps3851_attrs();
}

static const struct of_device_id hw_tps3851_wdt_dt_ids[] = {
	{ .compatible = "linux,wdt-tps3851" },
	{ }
};
MODULE_DEVICE_TABLE(of, hw_tps3851_wdt_dt_ids);

static struct platform_driver tps3851_wdt_driver = {
	.driver = {
		.name = "hw_tps3851_wdt",
		.of_match_table = hw_tps3851_wdt_dt_ids,
	},
	.probe = wdt_probe,
	.remove = wdt_remove,
};

static int __init wdt_drv_init(void)
{
	return platform_driver_register(&tps3851_wdt_driver);
}

static void __exit wdt_drv_exit(void)
{
	platform_driver_unregister(&tps3851_wdt_driver);
}

module_init(wdt_drv_init);
module_exit(wdt_drv_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("Driver for TPS3851 watchdog timer");