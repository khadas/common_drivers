// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#define DEBUG
#include <linux/amlogic/wifi_dt.h>
#include <linux/amlogic/dhd_buf.h>

#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/of_irq.h>
#include <linux/delay.h>
#include <linux/cdev.h>
#include <linux/proc_fs.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/amlogic/cpu_version.h>
#include <linux/io.h>
#include <linux/amlogic/pm.h>
#include <linux/uaccess.h>
#include <linux/pci.h>
#include <linux/amlogic/aml_sd.h>
#include <linux/printk.h>
#include <linux/init.h>
#include <linux/amlogic/gki_module.h>
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
#include <linux/rfkill.h>
#endif
#ifdef CONFIG_AMLOGIC_PWM_32K
#include <linux/pwm.h>
#include <linux/amlogic/pwm-meson.h>
#include <linux/amlogic/pwm-meson-tee.h>
#endif
#include <gpiolib-of.h>
#define OWNER_NAME "sdio_wifi"

static char aml_wifi_chip_type[15] = "NULL";

struct pcie_wifi_chip {
	unsigned int vendor;
	unsigned int device;
};

static const struct pcie_wifi_chip pcie_wifi[] = {
	{0x16c3, 0xabcd},
	{0x1556, 0x1111}
};

int wifi_power_gpio;
int wifi_power_gpio2;

#ifdef CONFIG_AMLOGIC_PWM_32K
/*
 *there are two pwm channel outputs using one gpio
 *for gxtvbb and the follows soc
 */
struct pwm_double_data {
	struct pwm_device *pwm;
	unsigned int duty_cycle;
	unsigned int pwm_times;
};

struct pwm_double_datas {
	int num_pwm;
	struct pwm_double_data pwms[2];
};

struct pwm_single_data {
	struct pwm_device *pwm;
	unsigned int duty_cycle;
};
#endif

struct wifi_plat_info {
	int interrupt_pin;
	int irq_num;
	int irq_trigger_type;

	int power_on_pin;
	int power_on_pin_level;
	int power_on_pin_OD;
	int power_on_pin2;
	int chip_en_pin;
	int power_init_off;

	int clock_32k_pin;
	int wifi_pwm_tee;
	struct gpio_desc *interrupt_desc;
	struct gpio_desc *powe_desc;

	int plat_info_valid;
	struct pinctrl *p;
	struct device		*dev;
#ifdef CONFIG_AMLOGIC_PWM_32K
	struct pwm_double_datas ddata;
	struct pwm_single_data sdata;
#endif
};

#define WIFI_POWER_MODULE_NAME	"wifi_power"
#define WIFI_POWER_DRIVER_NAME	"wifi_power"
#define WIFI_POWER_DEVICE_NAME	"wifi_power"
#define WIFI_POWER_CLASS_NAME	"wifi_power"

#define WIFI_MAC_MODULE_NAME	"wifi_mac"
#define WIFI_MAC_DRIVER_NAME	"wifi_mac"
#define WIFI_MAC_DEVICE_NAME	"wifi_mac"
#define WIFI_MAC_CLASS_NAME	"wifi_mac"

#define USB_POWER_UP    _IO('m', 1)
#define USB_POWER_DOWN  _IO('m', 2)
#define WIFI_POWER_UP    _IO('m', 3)
#define WIFI_POWER_DOWN  _IO('m', 4)
#define SDIO_GET_DEV_TYPE  _IO('m', 5)
#define CLR_BT_POWER_BIT   _IO('m', 6)
#define GET_AML_WIFI_MODULE  _IO('m', 7)
static struct wifi_plat_info wifi_info;

static dev_t wifi_power_devno;
static struct cdev *wifi_power_cdev;
static struct device *devp;
struct wifi_power_platform_data *pdata;

static dev_t wifi_mac_devno;
static struct cdev *wifi_mac_cdev;
static struct device *wifi_mac_devp;
#ifdef CONFIG_AMLOGIC_PWM_32K
static struct pwm_state pwm_channel0_state;
static struct pwm_state pwm_channel1_state;
static struct pwm_device *gpwm0;
static struct pwm_device *gpwm1;
#endif

static int usb_power;
#define BT_BIT	0
#define WIFI_BIT	1
static DEFINE_MUTEX(wifi_bt_mutex);

static int usb2t_mode;

#define WIFI_INFO(fmt, args...)	\
	pr_info("[%s] " fmt, __func__, ##args)

#define WIFI_DEBUG(fmt, args...)	\
	pr_debug("[%s] " fmt, __func__, ##args)

#ifdef CONFIG_OF
static const struct of_device_id wifi_match[] = {
	{
		.compatible = "amlogic, aml-wifi",
		.data		= (void *)&wifi_info
	},
	{},
};

static struct wifi_plat_info *wifi_get_driver_data
	(struct platform_device *pdev)
{
	const struct of_device_id *match;

	match = of_match_node(wifi_match, pdev->dev.of_node);
	if (!match)
		return NULL;
	return (struct wifi_plat_info *)match->data;
}
#else
#define wifi_match NULL
#endif

#define SHOW_PIN_OWN(pin_str, pin_num)	\
	WIFI_DEBUG("%s(%d)\n", pin_str, pin_num)

#ifdef CONFIG_PCI
int is_pcie_wifi(void)
{
	struct pci_dev *device = NULL;
	int n = 0;
	int i = 0;

	n = (int)(sizeof(pcie_wifi) / sizeof(struct pcie_wifi_chip));
	for (i = 0; i < n; i++) {
		device = pci_get_device(pcie_wifi[i].vendor,
			pcie_wifi[i].device, NULL);
		if (device) {
			//WIFI_INFO("found device 0x%x:0x%x!\n",
				//pcie_wifi[i].vendor, pcie_wifi[i].device);
			return 1;
		}
	}
	return 0;
}
#else
int is_pcie_wifi(void)
{
	return 0;
}
#endif

static int set_power(int value)
{
	if (!wifi_info.power_on_pin_OD) {
		if (wifi_info.power_on_pin_level)
			return gpio_direction_output(wifi_info.power_on_pin,
					!value);
		else
			return gpio_direction_output(wifi_info.power_on_pin,
					value);
	} else {
		if (wifi_info.power_on_pin_level) {
			if (value)
				gpio_direction_input(wifi_info.power_on_pin);
			else
				gpio_direction_output(wifi_info.power_on_pin,
						      0);
		} else {
			if (value)
				gpio_direction_output(wifi_info.power_on_pin,
						      0);
			else
				gpio_direction_input(wifi_info.power_on_pin);
		}
	}
	return 0;
}

static int set_power2(int value)
{
	if (wifi_info.power_on_pin_level)
		return gpio_direction_output(wifi_info.power_on_pin2,
				!value);
	else
		return gpio_direction_output(wifi_info.power_on_pin2,
				value);
}

static int set_wifi_power(int is_power)
{
	int ret = 0;

	WIFI_DEBUG("pid: %d comm: %s, power %s!\n", current->pid,
		current->comm, is_power ? "UP" : "DOWN");

	if (is_power) {
		if (wifi_info.power_on_pin) {
			ret = set_power(1);
			if (ret)
				WIFI_INFO("power up failed(%d)\n", ret);
		}
		if (wifi_info.power_on_pin2) {
			ret = set_power2(1);
			if (ret)
				WIFI_INFO("power2 up failed(%d)\n", ret);
		}
	} else {
		if (wifi_info.power_on_pin) {
			ret = set_power(0);
			if (ret)
				WIFI_INFO("power down failed(%d)\n", ret);
		}
		if (wifi_info.power_on_pin2) {
			ret = set_power2(0);
			if (ret)
				WIFI_INFO("power2 down failed(%d)\n", ret);
		}
	}
	return ret;
}

static void usb_power_control(int is_power, int shift)
{
	mutex_lock(&wifi_bt_mutex);
	if (is_power) {
		if (!usb_power) {
			set_wifi_power(is_power);
			WIFI_INFO("Set %s power on !\n",
				  (shift ? "WiFi" : "BT"));
			msleep(200);
			sdio_reinit();
		} else if (shift == BT_BIT) {
			msleep(200);
		}
		usb_power |= (1 << shift);
		WIFI_INFO("Set %s power on !\n",
			  (shift ? "WiFi" : "BT"));
	} else {
		usb_power &= ~(1 << shift);
		if (!usb_power) {
			set_wifi_power(is_power);
			msleep(200);
			WIFI_INFO("Set %s power down\n",
				  (shift ? "WiFi" : "BT"));
		} else if (shift == BT_BIT) {
			msleep(200);
		}
	}
	mutex_unlock(&wifi_bt_mutex);
}

void set_usb_bt_power(int is_power)
{
	if (!is_pcie_wifi())
		usb_power_control(is_power, BT_BIT);
}
EXPORT_SYMBOL(set_usb_bt_power);

void set_usb_wifi_power(int is_power)
{
	if (!is_pcie_wifi())
		usb_power_control(is_power, WIFI_BIT);
}
EXPORT_SYMBOL(set_usb_wifi_power);
static int  wifi_power_open(struct inode *inode, struct file *file)
{
	struct cdev *cdevp = inode->i_cdev;

	file->private_data = cdevp;
	return 0;
}

static int  wifi_power_release(struct inode *inode, struct file *file)
{
	return 0;
}

#ifdef CONFIG_PCI
void pci_remove(void)
{
	struct pci_dev *device = NULL;
	struct pci_dev *devicebus = NULL;
	int n = 0;
	int i = 0;

	//WIFI_INFO("pci remove!\n");
	n = (int)(sizeof(pcie_wifi) / sizeof(struct pcie_wifi_chip));
	for (i = 0; i < n; i++) {
		device = pci_get_device(pcie_wifi[i].vendor,
			pcie_wifi[i].device, NULL);
		if (device) {
			//WIFI_INFO("found device 0x%x:0x%x, remove it!\n",
				//pcie_wifi[i].vendor, pcie_wifi[i].device);
			devicebus = device->bus->self;
			pci_stop_and_remove_bus_device_locked(device);
			if (devicebus) {
				//WIFI_INFO("remove bus!\n");
				pci_stop_and_remove_bus_device_locked(devicebus);
			}
		}
	}
}
EXPORT_SYMBOL(pci_remove);

void pci_reinit(void)
{
	struct pci_bus *bus = NULL;
	int cnt = 20;

	//WIFI_INFO("pci wifi reinit!\n");

	pci_lock_rescan_remove();
	while ((bus = pci_find_next_bus(bus)) != NULL) {
		pci_rescan_bus(bus);
		//WIFI_INFO("rescanning pci device\n");
		cnt--;
		if (cnt <= 0)
			break;
	}
	pci_unlock_rescan_remove();
}
#else
void pci_remove(void)
{
	//WIFI_INFO("PCI removed!\n");
}

void pci_reinit(void)
{
	//WIFI_INFO("PCI disabled!\n");
}
#endif
EXPORT_SYMBOL(pci_reinit);

#ifdef CONFIG_PCI
void pci_remove_reinit(unsigned int vid, unsigned int pid, unsigned int del_bus)
{
	struct pci_bus *bus = NULL;
	struct pci_dev *dev_device = NULL;
	struct pci_dev *dev_bus = NULL;
	int cnt = 20;

	//WIFI_INFO("pci wifi remove and reinit\n");
	dev_device = pci_get_device(vid, pid, NULL);

	if (dev_device) {
		//WIFI_INFO("device 0x%x:0x%x found, remove it\n", vid, pid);
		dev_bus = dev_device->bus->self;
		pci_stop_and_remove_bus_device_locked(dev_device);

		if (del_bus > 0 && dev_bus) {
			//WIFI_INFO("remove ths bus this device on!\n");
			pci_stop_and_remove_bus_device_locked(dev_bus);
		}
	} else {
		//WIFI_INFO("target pci device not found 0x%x:0x%x\n", vid, pid);
	}

	set_usb_wifi_power(0);
	set_usb_wifi_power(1);

	pci_lock_rescan_remove();
	while ((bus = pci_find_next_bus(bus)) != NULL) {
		pci_rescan_bus(bus);
		//WIFI_INFO("rescanning pci device\n");
		cnt--;
		if (cnt <= 0)
			break;
	}
	pci_unlock_rescan_remove();
}
#else
void pci_remove_reinit(unsigned int vid, unsigned int pid, unsigned int del_bus)
{
	//WIFI_INFO("PCI disabled!\n");
}
#endif
EXPORT_SYMBOL(pci_remove_reinit);

static long wifi_power_ioctl(struct file *filp,
			     unsigned int cmd, unsigned long arg)
{
	char dev_type[10] = {'\0'};

	switch (cmd) {
	case USB_POWER_UP:
		set_usb_wifi_power(0);
		set_usb_wifi_power(1);
		WIFI_INFO(KERN_INFO "ioctl Set usb_sdio wifi power up!\n");
		break;
	case USB_POWER_DOWN:
		set_usb_wifi_power(0);
		WIFI_INFO(KERN_INFO "ioctl Set usb_sdio wifi power down!\n");
		break;
	case WIFI_POWER_UP:
//		pci_remove();
		set_usb_wifi_power(0);
		set_usb_wifi_power(1);
//		pci_reinit();
		WIFI_INFO("Set sdio wifi power up!\n");
		break;
	case WIFI_POWER_DOWN:
		set_usb_wifi_power(0);
		WIFI_INFO("ioctl Set sdio wifi power down!\n");
		break;
	case SDIO_GET_DEV_TYPE:
		if (!get_wifi_inf())
			return -ENOTTY;

		if (strlen(get_wifi_inf()) >= sizeof(dev_type)) {
			memcpy(dev_type, get_wifi_inf(),
			       (sizeof(dev_type) - 1));
			dev_type[sizeof(dev_type) - 1] = '\0';
		} else {
			memcpy(dev_type, get_wifi_inf(),
			       strlen(get_wifi_inf()));
			dev_type[strlen(get_wifi_inf())] = '\0';
		}
		WIFI_INFO("wifi interface dev type: %s, length = %d\n",
			  dev_type, (int)strlen(dev_type));
		if (copy_to_user((char __user *)arg,
				 dev_type, strlen(dev_type)))
			return -ENOTTY;
		break;
	case GET_AML_WIFI_MODULE:
		//if (memcmp(aml_wifi_chip_type, "NULL", 4))
			//WIFI_INFO("aml module chip is %s", aml_wifi_chip_type);
		if (copy_to_user((char __user *)arg,
					aml_wifi_chip_type, 10))
			return -ENOTTY;
		break;
	case CLR_BT_POWER_BIT:
		usb_power &= ~(1 << BT_BIT);
		WIFI_INFO("CUR status: %d\n", usb_power);
		break;
	default:
		WIFI_INFO("usb %s: default !!!\n", __func__);
		return -EINVAL;
	}
	return 0;
}

static struct class *wifi_dt_class;
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
static struct rfkill *wlan_rfk;

static int wlan_set_block(void *data, bool blocked)
{
#if IS_ENABLED(CONFIG_AMLOGIC_RFKILL_INIT_SW_UNBLOCK)
	static bool rfkill_state = true;

	if (rfkill_state == blocked) {
		WIFI_INFO("wifi rfkill already blocked\n");
		return 0;
	}

	rfkill_state = blocked;
#endif

	if (!blocked) {
		set_usb_wifi_power(0);
		set_usb_wifi_power(1);
		WIFI_INFO("AML_WIFI: going ON\n");
	} else {
		set_usb_wifi_power(0);
		WIFI_INFO("AML_WIFI: going OFF\n");
	}
	return 0;
}

static const struct rfkill_ops wlan_rfkill_ops = {
	.set_block = wlan_set_block,
};
#endif

static ssize_t power_show(const struct class *class,
			const struct class_attribute *attr,
			char *_buf)
{
	if (!_buf)
		return -EINVAL;

	return sprintf(_buf, "%s%s%s",
		"wifi power ctrl:\n",
		"1=power on\n",
		"2=power down\n");
}

static ssize_t power_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t count)
{
	int ret = -EINVAL;
	unsigned char cmd = 0;

	if (!buf || 0 != kstrtou8(buf, 0, &cmd))
		return ret;

	WIFI_INFO("wifi power ctrl: cmd = %d\n", (int)cmd);
	switch (cmd) {
	case 1:
//		pci_remove();
		set_usb_wifi_power(0);
		set_usb_wifi_power(1);
//		pci_reinit();
		WIFI_INFO("set wifi power up!\n");
		break;
	case 2:
		set_usb_wifi_power(0);
		WIFI_INFO("set wifi power down!\n");
		break;
	default:
		WIFI_INFO("wifi power ctrl: Invalid parameter!!!\n");
		return ret;
	}

	return count;
}
static CLASS_ATTR_RW(power);

static int wifi_mac_open(struct inode *inode, struct file *file)
{
	return 0;
}

static ssize_t wifi_mac_write(struct file *file, const char __user *buf,
				size_t count, loff_t *ppos);

static const struct file_operations wifi_power_fops = {
	.unlocked_ioctl = wifi_power_ioctl,
	.compat_ioctl = wifi_power_ioctl,
	.open	= wifi_power_open,
	.release	= wifi_power_release,
};

static const struct file_operations wifi_mac_fops = {
	.open = wifi_mac_open,
	.write = wifi_mac_write,
};

static struct class wifi_power_class = {
	.name		= WIFI_POWER_CLASS_NAME,
};

static int wifi_setup_dt(void)
{
	int ret;

	//WIFI_DEBUG("[%s] is enter\n", __func__);
	if (!wifi_info.plat_info_valid) {
		//WIFI_INFO("%s : invalid device tree setting\n", __func__);
		return -1;
	}

	/* setup irq */
	if (wifi_info.interrupt_pin) {
		ret = gpio_request(wifi_info.interrupt_pin,
				   OWNER_NAME);
		if (ret)
			WIFI_INFO("interrupt_pin request failed(%d)\n", ret);

		ret = gpio_direction_input(wifi_info.interrupt_pin);
		if (ret)
			WIFI_INFO("set interrupt_pin input failed(%d)\n", ret);

		wifi_info.irq_num = gpio_to_irq(wifi_info.interrupt_pin);
		if (wifi_info.irq_num)
			WIFI_DEBUG("irq num is:(%d)\n", wifi_info.irq_num);

		SHOW_PIN_OWN("interrupt_pin", wifi_info.interrupt_pin);
	}

	/* setup power */
	if (wifi_info.chip_en_pin) {
		ret = gpio_request(wifi_info.chip_en_pin, OWNER_NAME);
		if (ret)
			WIFI_INFO("chip_en_pin request failed(%d)\n", ret);
		ret = gpio_direction_output(wifi_info.chip_en_pin, 0);
		if (ret)
			WIFI_INFO("chip_en_pin output 0 failed(%d)\n", ret);
		msleep(20);
		ret = gpio_direction_output(wifi_info.chip_en_pin, 1);
		if (ret)
			WIFI_INFO("chip_en_pin output 1 failed(%d)\n", ret);
		SHOW_PIN_OWN("chip_en_pin", wifi_info.chip_en_pin);
	}

	if (wifi_info.power_on_pin) {
		ret = gpio_request(wifi_info.power_on_pin, OWNER_NAME);
		if (ret)
			WIFI_INFO("power_on_pin request failed(%d)\n", ret);
#if IS_ENABLED(CONFIG_AMLOGIC_RFKILL_INIT_SW_UNBLOCK)
		WIFI_INFO("%s wifi power_on down need by bt_drv in linux platform\n", __func__);
#else
		if (wifi_info.power_init_off) {
			if (wifi_info.power_on_pin_level)
				ret = set_power(1);
			else
				ret = set_power(0);
		} else {
			if (wifi_info.power_on_pin_level)
				ret = set_power(0);
			else
				ret = set_power(1);
		}
		if (ret)
			WIFI_INFO("power_on_pin output failed(%d)\n", ret);
#endif
		SHOW_PIN_OWN("power_on_pin", wifi_info.power_on_pin);
	}

	if (wifi_info.power_on_pin2) {
		ret = gpio_request(wifi_info.power_on_pin2,
				   OWNER_NAME);
		if (ret)
			WIFI_INFO("power_on_pin2 request failed(%d)\n", ret);
		if (wifi_info.power_on_pin_level)
			ret = set_power2(1);
		else
			ret = set_power2(0);
		if (ret)
			WIFI_INFO("power_on_pin2 output failed(%d)\n", ret);
		SHOW_PIN_OWN("power_on_pin2", wifi_info.power_on_pin2);
	}

	return 0;
}

static void wifi_teardown_dt(void)
{
	//WIFI_INFO("%s is enter\n", __func__);
	if (!wifi_info.plat_info_valid) {
		//WIFI_INFO("%s : invalid device tree setting\n", __func__);
		return;
	}

	if (wifi_info.power_on_pin)
		gpio_free(wifi_info.power_on_pin);

	if (wifi_info.power_on_pin2)
		gpio_free(wifi_info.power_on_pin2);

	if (wifi_info.interrupt_pin)
		gpio_free(wifi_info.interrupt_pin);
}

#ifdef CONFIG_AMLOGIC_PWM_32K
/*
 * for gxb ,m8b soc
 * single pwm channel
 */
int pwm_single_channel_conf(struct wifi_plat_info *plat)
{
	struct pwm_device *pwm = plat->sdata.pwm;
	struct pwm_state pstate;
	int duty_value;
	int ret;

	/* get pwm duty_cycle property */
	ret = of_property_read_u32(plat->dev->of_node, "duty_cycle",
				   &duty_value);
	if (ret) {
		pr_err("not config pwm duty_cycle");
		return ret;
	}
	/* get pwm device */
	pwm = devm_pwm_get(plat->dev, NULL);
	if (IS_ERR(pwm)) {
		ret = PTR_ERR(pwm);
		dev_err(plat->dev, "Failed to get PWM: %d\n", ret);
		return ret;
	}
	/* config pwm */
	pwm_init_state(pwm, &pstate);
	pwm_config(pwm, duty_value, pstate.period);
	pwm_enable(pwm);

	//WIFI_DEBUG("pwm period val=%lld, pwm duty val=%lld\n",
		  //pstate.period, pstate.duty_cycle);
	//WIFI_INFO("wifi pwm conf ok\n");

	return 0;
}

int pwm_double_channel_conf_dt(struct wifi_plat_info *plat)
{
	int ret;
	struct fwnode_handle *fwnode;

	/*request for pwm device */
	device_for_each_child_node(plat->dev, fwnode) {
		struct pwm_double_data *pdata =
			&plat->ddata.pwms[plat->ddata.num_pwm];

		pdata->pwm = devm_fwnode_pwm_get(plat->dev, fwnode, NULL);
		if (IS_ERR(pdata->pwm)) {
			ret = PTR_ERR(pdata->pwm);
			dev_err(plat->dev, "unable to request PWM%d, ret = %d\n",
				plat->ddata.num_pwm, ret);
			return ret;
		}
		ret = fwnode_property_read_u32(fwnode, "duty-cycle",
					   &pdata->duty_cycle);
		if (ret) {
			pr_err("not %d duty_cycle parameters\n",
			       plat->ddata.num_pwm);
			return ret;
		}
		ret = fwnode_property_read_u32(fwnode, "times",
					   &pdata->pwm_times);
		if (ret) {
			pr_err("not %d pwm_times parameters\n",
			       plat->ddata.num_pwm);
			return ret;
		}
		plat->ddata.num_pwm++;
	}
	//WIFI_DEBUG("wifi pwm dt ok\n");

	return 0;
}

/*
 *configuration for double pwm
 */
int pwm_double_channel_conf(struct wifi_plat_info *plat)
{
	struct pwm_double_data pwm_data1 = plat->ddata.pwms[0];
	struct pwm_double_data pwm_data2 = plat->ddata.pwms[1];
	struct pwm_device *pwm1 = pwm_data1.pwm;
	struct pwm_device *pwm2 = pwm_data2.pwm;
	void *meson1 = NULL;
	void *meson2 = NULL;
	struct pwm_state pstate1;
	struct pwm_state pstate2;
	unsigned int pwm1_duty = pwm_data1.duty_cycle;
	unsigned int pwm1_times = pwm_data1.pwm_times;
	unsigned int pwm2_duty = pwm_data2.duty_cycle;
	unsigned int pwm2_times = pwm_data2.pwm_times;
	int ret = 0;

	if (plat->wifi_pwm_tee) {
		meson1 = to_meson_pwm_tee(pwm1->chip);
		meson2 = to_meson_pwm_tee(pwm2->chip);
	} else {
		meson1 = to_meson_pwm(pwm1->chip);
		meson2 = to_meson_pwm(pwm2->chip);
	}

	/*init for pwm2 device*/
	pwm_init_state(pwm1, &pstate1);
	pwm_init_state(pwm2, &pstate2);

	pwm_config(pwm1, pwm1_duty, pstate1.period);
	pwm_config(pwm2, pwm2_duty, pstate2.period);

	if (plat->wifi_pwm_tee)
		ret = pwm_set_times_tee((struct meson_pwm_tee *)meson1, pwm1->hwpwm, pwm1_times);
	else
		ret = pwm_set_times((struct meson_pwm *)meson1, pwm1->hwpwm, pwm1_times);

	if (ret) {
		pr_err("[%s][%d]wifi: pwm_set_times filed\n",
		       __func__, __LINE__);
		return ret;
	}
	if (plat->wifi_pwm_tee)
		ret = pwm_set_times_tee((struct meson_pwm_tee *)meson2, pwm2->hwpwm, pwm2_times);
	else
		ret = pwm_set_times((struct meson_pwm *)meson2, pwm2->hwpwm, pwm2_times);

	if (ret) {
		pr_err("[%s][%d]wifi: pwm_set_times filed\n",
		       __func__, __LINE__);
		return ret;
	}
	pwm_enable(pwm1);
	pwm_enable(pwm2);
	//WIFI_DEBUG("wifi pwm conf ok\n");

	return 0;
}
#endif

static int wifi_dev_probe(struct platform_device *pdev)
{
	int ret;

#ifdef CONFIG_OF
	struct wifi_plat_info *plat;
	const char *value;
	int buf_level = 0;
	//struct gpio_desc *desc;
#else
	struct wifi_plat_info *plat =
	 (struct wifi_plat_info *)(pdev->dev.platform_data);
#endif

#ifdef CONFIG_OF
	if (pdev->dev.of_node) {
		plat = wifi_get_driver_data(pdev);
		plat->plat_info_valid = 0;
		plat->dev = &pdev->dev;

		ret = of_property_read_string(pdev->dev.of_node,
					      "interrupt-gpios", &value);
		if (ret) {
			WIFI_INFO("no interrupt pin");
			plat->interrupt_pin = 0;
		} else {
			plat->interrupt_pin = of_get_named_gpio
							(pdev->dev.of_node,
							"interrupt-gpios",
							0);
			ret = of_property_read_string(pdev->dev.of_node,
						      "irq_trigger_type",
						      &value);
			if (ret) {
				WIFI_INFO("no irq_trigger_type");
				plat->irq_trigger_type = 0;
				return -1;
			}

			if (strcmp(value, "IRQF_TRIGGER_HIGH") == 0) {
				plat->irq_trigger_type = IRQF_TRIGGER_HIGH;
			} else if (strcmp(value, "IRQF_TRIGGER_LOW") == 0) {
				plat->irq_trigger_type = IRQF_TRIGGER_LOW;
			} else if (strcmp(value, "IRQF_TRIGGER_RISING") == 0) {
				plat->irq_trigger_type = IRQF_TRIGGER_RISING;
			} else if (strcmp(value, "IRQF_TRIGGER_FALLING") == 0) {
				plat->irq_trigger_type = IRQF_TRIGGER_FALLING;
			} else {
				WIFI_INFO("unknown irq trigger type-%s\n",
					  value);
				return -1;
			}
		}

		if (!usb2t_mode) {
			ret = of_property_read_string(pdev->dev.of_node,
					      "power_on-gpios", &value);
			if (ret) {
				WIFI_DEBUG("no power_on_pin");
				plat->power_on_pin = 0;
				plat->power_on_pin_OD = 0;
			} else {
				wifi_power_gpio = 1;
				plat->power_on_pin = of_get_named_gpio
							(pdev->dev.of_node,
							"power_on-gpios",
							0);
			}
		}

		ret = of_property_read_u32(pdev->dev.of_node,
					   "power_on_pin_level",
					   &plat->power_on_pin_level);

		ret = of_property_read_u32(pdev->dev.of_node,
					   "power_on_pin_OD",
					   &plat->power_on_pin_OD);
		if (ret)
			plat->power_on_pin_OD = 0;
		pr_debug("wifi: power_on_pin_OD = %d;\n", plat->power_on_pin_OD);

		if (!usb2t_mode) {
			ret = of_property_read_string(pdev->dev.of_node,
					      "power_on_2-gpios", &value);
			if (ret) {
				WIFI_DEBUG("no power_on_pin2");
				plat->power_on_pin2 = 0;
			} else {
				wifi_power_gpio2 = 1;
				plat->power_on_pin2 = of_get_named_gpio
							(pdev->dev.of_node,
							"power_on_2-gpios",
							0);
			}
		}

		ret = of_property_read_string(pdev->dev.of_node,
					      "chip_en-gpios", &value);
		if (ret) {
			WIFI_DEBUG("no chip_en_pin");
			plat->chip_en_pin = 0;
		} else {
			plat->chip_en_pin = of_get_named_gpio
							(pdev->dev.of_node,
							"chip_en-gpios",
							0);
		}

		if (of_get_property(pdev->dev.of_node, "wifi_pwm_tee", NULL)) {
			plat->wifi_pwm_tee = 1;
			WIFI_INFO("wifi_pwm_tee = 1\n");
		} else {
			plat->wifi_pwm_tee = 0;
			WIFI_INFO("wifi_pwm_tee = 0\n");
		}

#ifdef CONFIG_AMLOGIC_PWM_32K
		if (!of_get_property(pdev->dev.of_node, "disable-wifi-32k", NULL)) {
			if (of_get_property(pdev->dev.of_node, "single_pwm", NULL)) {
				//WIFI_INFO("use single channel\n");
				ret = pwm_single_channel_conf(plat);
				if (ret)
					pr_err("pwm config err\n");
			} else {
				//WIFI_INFO("use double channel\n");
				ret = pwm_double_channel_conf_dt(plat);
				if (!ret) {
					pwm_double_channel_conf(plat);

					gpwm0 = plat->ddata.pwms[0].pwm;
					pwm_get_state(gpwm0, &pwm_channel0_state);

					gpwm1 = plat->ddata.pwms[1].pwm;
					pwm_get_state(gpwm1, &pwm_channel1_state);
				} else if (ret == -EPROBE_DEFER)
					goto out;
			}
		}
#endif
		if (!of_property_read_u32(pdev->dev.of_node,
			"wifi_static_buf", &buf_level)) {
			WIFI_INFO("buf_level is :%d\n", buf_level);
			//buf_level 0: aml wifi
			//buf_level 1: dhd wifi for linux no VTS
			//buf_level 2: dhd wifi for android
			bcmdhd_init_wlan_mem(buf_level);
		}
		plat->plat_info_valid = 1;

		if (!(plat->interrupt_pin)) {
			WIFI_INFO("interrupt_pin=%d\n", plat->interrupt_pin);
			WIFI_INFO("irq_num=%d, irq_trigger_type=%d\n",
				  plat->irq_num, plat->irq_trigger_type);
			WIFI_INFO("power_on_pin=%d\n", plat->power_on_pin);
			//WIFI_INFO("clock_32k_pin=%d\n", plat->clock_32k_pin);
		}
	}
#endif
	ret = alloc_chrdev_region(&wifi_power_devno,
				  0, 1, WIFI_POWER_DRIVER_NAME);
	if (ret < 0) {
		ret = -ENODEV;
		goto out;
	}
	ret = class_register(&wifi_power_class);
	if (ret < 0)
		goto error1;
	wifi_power_cdev = cdev_alloc();
	if (!wifi_power_cdev)
		goto error2;
	cdev_init(wifi_power_cdev, &wifi_power_fops);
	wifi_power_cdev->owner = THIS_MODULE;
	ret = cdev_add(wifi_power_cdev, wifi_power_devno, 1);
	if (ret)
		goto error3;
	devp = device_create(&wifi_power_class, NULL,
			     wifi_power_devno, NULL, WIFI_POWER_DEVICE_NAME);
	if (IS_ERR(devp)) {
		ret = PTR_ERR(devp);
		goto error3;
	}
	devp->platform_data = pdata;

	wifi_setup_dt();

#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
	wlan_rfk = rfkill_alloc("wlan-dev", &pdev->dev,
				RFKILL_TYPE_WLAN,
				&wlan_rfkill_ops, NULL);
	if (!wlan_rfk) {
		WIFI_DEBUG("wlan rfkill alloc fail\n");
		ret = -ENOMEM;
		goto error_rfk_alloc;
	}

#if IS_ENABLED(CONFIG_AMLOGIC_RFKILL_INIT_SW_UNBLOCK)
	WIFI_INFO("wlan_rfkill_init as default unblock");
	rfkill_init_sw_state(wlan_rfk, false); /* default power on */
#else
	WIFI_INFO("wlan_rfkill_init as default block");
	rfkill_init_sw_state(wlan_rfk, true);  /* default power off */
#endif
	ret = rfkill_register(wlan_rfk);
	if (ret) {
		WIFI_INFO("wlan rfkill_register fail\n");
		goto error_rfkill;
	}
#endif
	wifi_dt_class = class_create("aml_wifi");
	ret = class_create_file(wifi_dt_class, &class_attr_power);
	/********wifi rand mac***********/
	ret = alloc_chrdev_region(&wifi_mac_devno, 0, 1, WIFI_MAC_DEVICE_NAME);
	if (ret < 0)
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
		goto error_rfk_alloc;
#else
		goto error3;
#endif
	wifi_mac_cdev = cdev_alloc();
	if (!wifi_mac_cdev)
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
		goto error_rfk_alloc;
#else
		goto error3;
#endif
	cdev_init(wifi_mac_cdev, &wifi_mac_fops);
	wifi_mac_cdev->owner = THIS_MODULE;
	ret = cdev_add(wifi_mac_cdev, wifi_mac_devno, 1);
	if (ret)
		goto error4;
	wifi_mac_devp = device_create(wifi_dt_class, NULL,
					wifi_mac_devno, NULL, WIFI_MAC_DEVICE_NAME);
	if (IS_ERR(wifi_mac_devp)) {
		ret = PTR_ERR(wifi_mac_devp);
		goto error4;
	}
	device_init_wakeup(&pdev->dev, true);
	return 0;
error4:
	cdev_del(wifi_mac_cdev);
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
error_rfk_alloc:
	rfkill_unregister(wlan_rfk);
error_rfkill:
	rfkill_destroy(wlan_rfk);
	wlan_rfk = NULL;
#endif
error3:
	cdev_del(wifi_power_cdev);
error2:
	class_unregister(&wifi_power_class);
error1:
	unregister_chrdev_region(wifi_power_devno, 1);
out:
	return ret;
}

static void wifi_dev_remove(struct platform_device *pdev)
{
	//WIFI_INFO("%s is enter\n", __func__);
#if IS_ENABLED(CONFIG_AMLOGIC_WIFI_RFKILL)
	if (wlan_rfk) {
		rfkill_unregister(wlan_rfk);
		rfkill_destroy(wlan_rfk);
		wlan_rfk = NULL;
	}
#endif
	wifi_teardown_dt();
}

static int wifi_suspend(struct platform_device *pdev,
		pm_message_t state)
{
	return 0;
}

static int wifi_resume(struct platform_device *pdev)
{
	if (get_resume_method() == WIFI_WAKEUP)
		pm_wakeup_event(&pdev->dev, 5000);
	return 0;
}

static struct platform_driver wifi_plat_driver = {
	.probe = wifi_dev_probe,
	.remove = wifi_dev_remove,
	.driver = {
	.name = "aml_wifi",
	.owner = THIS_MODULE,
	.of_match_table = wifi_match
	},
	.suspend = wifi_suspend,
	.resume = wifi_resume,
};

static int get_usb2t_mode(char *str)
{
	int ret;

	ret = kstrtouint(str, 10, &usb2t_mode);
	if (ret)
		return -EINVAL;
	return 1;
}

__setup("usb2t_mode=", get_usb2t_mode);

int __init wifi_dt_init(void)
{
	int ret;

	ret = platform_driver_register(&wifi_plat_driver);
	return ret;
}

void __exit wifi_dt_exit(void)
{
	platform_driver_unregister(&wifi_plat_driver);
}

/**************** wifi mac *****************/
u8 WIFI_MAC[] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
u8 WIFI_MAC_RANDOM[] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
char wifi_mac[32] = {0};
char *wifimac;
#ifdef MODULE
__module_param(wifimac, charp, 0644);
#else
core_param(wifimac, wifimac, charp, 0644);
#endif
static unsigned char chartonum(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return (c - 'A') + 10;
	if (c >= 'a' && c <= 'f')
		return (c - 'a') + 10;
	return 0;
}

static int mac_addr_set(char *line)
{
	unsigned char mac[6] = {0};
	int i = 0;

	WIFI_INFO("try to wifi mac from emmc key!\n");
	for (i = 0; i < 6 && line[0] != '\0' && line[1] != '\0'; i++) {
		mac[i] = chartonum(line[0]) << 4 | chartonum(line[1]);
		line += 3;
	}
	if (i != 6) {
		WIFI_INFO("Invalid emmc MAC address format!\n");
		return -EINVAL;
	}
	memcpy(WIFI_MAC, mac, 6);
	snprintf(wifi_mac, sizeof(wifi_mac),
		 "%02x:%02x:%02x:%02x:%02x:%02x",
		 WIFI_MAC[0], WIFI_MAC[1], WIFI_MAC[2],
		 WIFI_MAC[3], WIFI_MAC[4], WIFI_MAC[5]);
	wifimac = (char *)wifi_mac;
	WIFI_INFO("uboot setup mac-addr: %x:%x:%x:%x:%x:%x\n",
		  WIFI_MAC[0], WIFI_MAC[1], WIFI_MAC[2],
		  WIFI_MAC[3], WIFI_MAC[4], WIFI_MAC[5]);

	return 1;
}

#ifdef MODULE
static char *mac_addr = "";

static int set_mac_addr(const char *val, const struct kernel_param *kp)
{
	param_set_charp(val, kp);

	return mac_addr_set(mac_addr);
}

static const struct kernel_param_ops mac_addr_ops = {
	.set = set_mac_addr,
	.get = param_get_charp,
};

__module_param_cb(mac_addr, &mac_addr_ops, &mac_addr, 0644);
MODULE_PARM_DESC(mac_addr, "mac addr");
#else
__setup("mac_wifi=", mac_addr_set);
#endif

/**************** wifi txt ext id (odmsn) *****************/
static int odmsn_txt_id = -1;

static int set_wifitxt_odmsn(char *str)
{
	u16 val;
	int err;

	err = kstrtou16(str, 16, &val);
	if (err)
		return err;

	odmsn_txt_id = val;
	return 1;
}
__setup("odmsn=", set_wifitxt_odmsn);

int get_txt_odmsn(void)
{
	return odmsn_txt_id;
}
EXPORT_SYMBOL(get_txt_odmsn);

static ssize_t wifi_mac_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
	int ret;
	int i = 0;
	char mac[20];
	unsigned char wifi_mac[6] = {0};

	if (count > 18) {
		WIFI_INFO("MAC addresses don't need to be that long.\n");
		return -EFAULT;
	}

	ret = copy_from_user(mac, buf, count);
	if (ret < 0) {
		WIFI_INFO("wifi rand mac write failed\n");
		return -EFAULT;
	}
	for (i = 0; i < 6 && mac[i * 3] != '\0' && mac[i * 3 + 1] != '\0'; i++)
		wifi_mac[i] = chartonum(mac[i * 3]) << 4 | chartonum(mac[i * 3 + 1]);
	if (i != 6) {
		WIFI_INFO("Invalid MAC addresses format\n");
		return -EINVAL;
	}

	memcpy(WIFI_MAC_RANDOM, wifi_mac, 6);

	WIFI_INFO("wifi rand mac is %x:%x:%x:%x:%x:%x\n",
		  WIFI_MAC_RANDOM[0], WIFI_MAC_RANDOM[1], WIFI_MAC_RANDOM[2],
		  WIFI_MAC_RANDOM[3], WIFI_MAC_RANDOM[4], WIFI_MAC_RANDOM[5]);

	return 0;
}

u8 *wifi_get_mac(void)
{
	return WIFI_MAC;
}
EXPORT_SYMBOL(wifi_get_mac);

u8 *wifi_get_mac_random(void)
{
	return WIFI_MAC_RANDOM;
}
EXPORT_SYMBOL(wifi_get_mac_random);

void aml_wifi_chip(const char *type)
{
	size_t len = strlen(type);

	if (len >= sizeof(aml_wifi_chip_type)) {
		WIFI_INFO("Input string is too long for aml_wifi_chip_type array.\n");
		return;
	}

	memset(aml_wifi_chip_type, 0, sizeof(aml_wifi_chip_type));
	strncpy(aml_wifi_chip_type, type, len);
}
EXPORT_SYMBOL(aml_wifi_chip);

void extern_wifi_set_enable(int is_on)
{
	mutex_lock(&wifi_bt_mutex);
	if (is_on) {
		set_wifi_power(1);
		WIFI_INFO("WIFI  Enable! %d\n", wifi_info.power_on_pin);
	} else {
		set_wifi_power(0);
		WIFI_INFO("WIFI  Disable! %d\n", wifi_info.power_on_pin);
	}
	mutex_unlock(&wifi_bt_mutex);
}
EXPORT_SYMBOL(extern_wifi_set_enable);

int wifi_irq_num(void)
{
	return wifi_info.irq_num;
}
EXPORT_SYMBOL(wifi_irq_num);

int wifi_irq_trigger_level(void)
{
	return wifi_info.irq_trigger_type;
}
EXPORT_SYMBOL(wifi_irq_trigger_level);

void extern_wifi_32k_set_enable(int is_on)
{
#ifdef CONFIG_AMLOGIC_PWM_32K
	if (!gpwm0)
		return;

	if (is_on) {
		pwm_channel0_state.enabled = true;
		pwm_channel1_state.enabled = true;
	} else {
		pwm_channel0_state.enabled = false;
		pwm_channel1_state.enabled = false;
	}
	pwm_apply_might_sleep(gpwm0, &pwm_channel0_state);
	pwm_apply_might_sleep(gpwm1, &pwm_channel1_state);
#endif
}
EXPORT_SYMBOL(extern_wifi_32k_set_enable);
