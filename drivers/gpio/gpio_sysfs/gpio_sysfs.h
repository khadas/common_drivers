/* SPDX-License-Identifier: GPL-2.0 */

#ifndef GPIO_SYSFS_H
#define GPIO_SYSFS_H

struct gpio_device;

#if IS_ENABLED(CONFIG_AMLOGIC_GPIO_SYSFS)

int gpiochip_sysfs_register(struct gpio_device *gdev);
void gpiochip_sysfs_unregister(struct gpio_device *gdev);

#else

static inline int gpiochip_sysfs_register(struct gpio_device *gdev)
{
	return 0;
}

static inline void gpiochip_sysfs_unregister(struct gpio_device *gdev)
{
}

#endif /* CONFIG_AMLOGIC_GPIO_SYSFS */

#endif /* GPIO_SYSFS_H */
