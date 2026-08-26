# SPDX-License-Identifier: GPL-2.0
#
# GPIO/PWM LED drivers and triggers (DDK out-of-tree builds)
# Copied from GKI common/drivers/leds; all symbols renamed with amlogic_ prefix.

# leds-gpio
LEDS_GPIO_MODULE_NAME = amlogic-leds-gpio
obj-$(CONFIG_AMLOGIC_LEDS_GPIO) += $(LEDS_GPIO_MODULE_NAME).o
$(LEDS_GPIO_MODULE_NAME)-y = leds_gpio.o

# leds-pwm
LEDS_PWM_MODULE_NAME = amlogic-leds-pwm
obj-$(CONFIG_AMLOGIC_LEDS_PWM) += $(LEDS_PWM_MODULE_NAME).o
$(LEDS_PWM_MODULE_NAME)-y = leds_pwm.o

# ledtrig-heartbeat
LEDTRIG_HEARTBEAT_MODULE_NAME = amlogic-ledtrig-heartbeat
obj-$(CONFIG_AMLOGIC_LEDS_TRIGGER_HEARTBEAT) += $(LEDTRIG_HEARTBEAT_MODULE_NAME).o
$(LEDTRIG_HEARTBEAT_MODULE_NAME)-y = ledtrig_heartbeat.o

# ledtrig-gpio
LEDTRIG_GPIO_MODULE_NAME = amlogic-ledtrig-gpio
obj-$(CONFIG_AMLOGIC_LEDS_TRIGGER_GPIO) += $(LEDTRIG_GPIO_MODULE_NAME).o
$(LEDTRIG_GPIO_MODULE_NAME)-y = ledtrig_gpio.o

# ledtrig-default-on
LEDTRIG_DEFAULT_ON_MODULE_NAME = amlogic-ledtrig-default-on
obj-$(CONFIG_AMLOGIC_LEDS_TRIGGER_DEFAULT_ON) += $(LEDTRIG_DEFAULT_ON_MODULE_NAME).o
$(LEDTRIG_DEFAULT_ON_MODULE_NAME)-y = ledtrig_default_on.o

# ledtrig-pattern
LEDTRIG_PATTERN_MODULE_NAME = amlogic-ledtrig-pattern
obj-$(CONFIG_AMLOGIC_LEDS_TRIGGER_PATTERN) += $(LEDTRIG_PATTERN_MODULE_NAME).o
$(LEDTRIG_PATTERN_MODULE_NAME)-y = ledtrig_pattern.o

# ledtrig-off
LEDTRIG_OFF_MODULE_NAME = amlogic-ledtrig-off
obj-$(CONFIG_AMLOGIC_LEDS_TRIGGER_OFF) += $(LEDTRIG_OFF_MODULE_NAME).o
$(LEDTRIG_OFF_MODULE_NAME)-y = ledtrig_off.o