// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */
#include <linux/module.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/string.h>
#include <sound/soc.h>
#include <linux/amlogic/gpiolib.h>
#include <linux/iio/consumer.h>
#include <sound/jack.h>
#include <linux/input.h>

#include "jack_detect.h"
#include "card.h"

/* codec-supplied headphone insertion state getter (NULL if none registered) */
static bool (*aml_hp_state_get)(void);
static struct snd_soc_card *aml_hp_card;

const struct jack_init_cfg jack_init_table[] = {
	// HP
	{
		.type_id = JACK_IDX_HP,
		.dt_gpio = "hp-det",
		.pin_name = "Headphones",
		.gpio_name = "Headphone detection",
		.jack_mask = SND_JACK_HEADPHONE,
	},
	// MIC
	{
		.type_id = JACK_IDX_MIC,
		.dt_gpio = "mic-det",
		.pin_name = "Mic",
		.gpio_name = "Mic detection",
		.jack_mask = SND_JACK_MICROPHONE,
	},
	// HEADSET
	{
		.type_id = JACK_IDX_HEADSET,
		.dt_gpio = "hs-det",
		.pin_name = "Headset",
		.gpio_name = "Headset detection",
		.jack_mask = SND_JACK_HEADSET,
	},
};

static int aml_snd_jack_set_key(struct snd_jack *jack, enum snd_jack_types type,
		     int keytype)
{
	int key = fls(SND_JACK_BTN_0) - fls(type);

	WARN_ON(jack->registered);

	if (!keytype || key >= ARRAY_SIZE(jack->key))
		return -EINVAL;

	jack->type |= type;
	jack->key[key] = keytype;
	return 0;
}

static void jack_audio_start_timer(struct aml_card_data *card_data, unsigned long delay)
{
	if (!timer_pending(&card_data->timer)) {
		card_data->timer.expires = jiffies + delay;
		add_timer(&card_data->timer);
	}
}

static void jack_audio_stop_timer(struct aml_card_data *card_data)
{
	if (!timer_pending(&card_data->timer))
		del_timer_sync(&card_data->timer);
	cancel_work_sync(&card_data->work);
}

static void jack_timer_func(struct timer_list *t)
{
	struct aml_card_data *card_data = from_timer(card_data, t, timer);
	unsigned long delay = msecs_to_jiffies(150);

	schedule_work(&card_data->work);
	mod_timer(&card_data->timer, jiffies + delay);
}

static int jack_audio_dev_detect(struct jack_dev_item *dev_item)
{
	int loop_num = 0;
	int change_cnt = 0;
	int cur_state = 0;

	if (!dev_item->det_enable)
		return -EINVAL;

	/* software-inject source: codec supplies the state, no GPIO */
	if (dev_item->from_codec) {
		if (!aml_hp_state_get)
			return -EINVAL;
		cur_state = aml_hp_state_get() ? 1 : 0;
	} else {
		if (IS_ERR_OR_NULL(dev_item->gpio_desc))
			return -EINVAL;
		cur_state = gpiod_get_value_cansleep(dev_item->gpio_desc);
		if (cur_state < 0)
			return -EIO;
	}

	dev_item->cur_state = cur_state;

	if (dev_item->from_codec) {
		/* codec already debounced (es8316 200ms); report on change only */
		if (dev_item->last_state != dev_item->cur_state) {
			dev_item->last_state = dev_item->cur_state;
			dev_item->det_status = dev_item->last_state;
			return dev_item->det_status;
		}
		return -EINVAL;
	}

	/* GPIO path: 5x50ms software debounce */
	if (dev_item->last_state != dev_item->cur_state) {
		while (loop_num < 5) {
			dev_item->cur_state = gpiod_get_value_cansleep(dev_item->gpio_desc);
			if (dev_item->last_state != dev_item->cur_state)
				change_cnt++;
			else
				change_cnt = 0;

			msleep_interruptible(50);
			loop_num++;
		}
		if (change_cnt >= 5) {
			dev_item->last_state = dev_item->cur_state;
			dev_item->det_status = dev_item->last_state;
		}
		return dev_item->det_status;
	}
	return -EINVAL;
}

static int mic_button_jack_detect(struct jack_dev_item *dev_item, struct iio_channel *mic_ch)
{
	int val = 0;
	int flag = 0;
	int jack_mask = 0;
	int ret = 0;

	if (IS_ERR_OR_NULL(mic_ch))
		return 0;
	ret = iio_read_channel_processed(mic_ch, &val);
	if (ret < 0) {
		pr_info("mic button read error\n");
		return 0;
	}
	if (val > 520 && val < 1000)
		flag = SND_JACK_BTN_3;
	else if (val <= 520 && val > 300)
		flag = SND_JACK_BTN_2;
	else if (val > 140 && val <= 300)
		flag = SND_JACK_BTN_0;
	jack_mask = SND_JACK_BTN_0 | SND_JACK_BTN_1 | SND_JACK_BTN_2 | SND_JACK_BTN_3,
	snd_soc_jack_report(&dev_item->jack.jack,
					flag, jack_mask);
	return flag;
}

static void jack_work_func(struct work_struct *work)
{
	struct aml_card_data *card_data = container_of(work, struct aml_card_data, work);
	struct jack_dev_item *dev_item;
	int flag, i;

	for (i = 0; i < JACK_DEV_NUM_MAX; i++) {
		dev_item = &card_data->jack_devs[i];
		if (!dev_item->det_enable)
			continue;
		if (dev_item->type_id == JACK_IDX_HEADSET && dev_item->detect_flag)
			mic_button_jack_detect(dev_item, card_data->mic_ch);
		flag = jack_audio_dev_detect(dev_item);
		if (flag < 0)
			continue;
		if (flag > 0)
			flag = dev_item->jack_mask;
		if (dev_item->detect_flag != flag) {
			pr_info("find jack detect from 0x%0x to 0x%0x, device mask: 0x%x\n",
					dev_item->detect_flag, flag, dev_item->jack_mask);
			dev_item->detect_flag = flag;
			if (!IS_ERR(&dev_item->jack.jack))
				snd_soc_jack_report(&dev_item->jack.jack,
					flag, dev_item->jack_mask);
		}
	}
}

static int aml_card_init_jack(struct snd_soc_card *card,
				struct aml_jack *sjack,
				const struct jack_init_cfg *init_cfg,
				const char *prefix)
{
	struct aml_card_data *priv = aml_card_to_priv(card);
	struct device *dev = card->dev;
	struct gpio_desc *det;
	struct jack_dev_item *dev_item;
	int idx = init_cfg->type_id;
	int ret;

	dev_item = &priv->jack_devs[idx];
	dev_item->det_enable = 0;
	dev_item->type_id = init_cfg->type_id;

	det = devm_gpiod_get(dev, init_cfg->dt_gpio, GPIOD_ASIS);
	if (IS_ERR(det)) {
		/*
		 * HEADSET with no GPIO in DTS: fall back to codec software-inject
		 * mode. The codec (e.g. es8316) registers a getter via
		 * aml_register_hp_state_get() and jack_detect polls it.
		 */
		if (init_cfg->type_id == JACK_IDX_HEADSET && aml_hp_state_get) {
			dev_item->det_enable = 1;
			dev_item->type_id = init_cfg->type_id;
			dev_item->jack_mask = init_cfg->jack_mask;
			dev_item->from_codec = 1;
			dev_item->gpio_desc = NULL;
			dev_item->cur_state = -1;
			dev_item->last_state = -1;
			dev_item->det_status = -1;
			dev_item->detect_flag = -1;
			ret = snd_soc_card_jack_new(card, init_cfg->pin_name,
					init_cfg->jack_mask, &sjack->jack);
			if (ret) {
				dev_err(dev, "Failed to create %s jack: %d\n",
					init_cfg->pin_name, ret);
				dev_item->det_enable = 0;
				return ret;
			}
			pr_info("find %s pin success! (codec software-inject)\n",
				init_cfg->pin_name);
			return 0;
		}
		return PTR_ERR(det);
	}

	sjack->pin.pin = init_cfg->pin_name;
	sjack->pin.mask = init_cfg->jack_mask;
	sjack->gpio.name = init_cfg->gpio_name;
	sjack->gpio.report = init_cfg->jack_mask;
	sjack->gpio.desc = det;
	sjack->gpio.invert = gpiod_is_active_low(det);
	sjack->gpio.debounce_time = 150;

	ret = gpiod_direction_input(det);
	if (ret) {
		dev_err(dev, "Failed to set %s GPIO to input: %d\n", init_cfg->gpio_name, ret);
		return ret;
	}

	ret = gpiod_set_pull(det, GPIOD_PULL_DIS);
	if (ret) {
		dev_err(dev, "set %s gpiod pull failed, ret %d, disable detect\n",
				init_cfg->gpio_name, ret);
		return ret;
	}

	ret = snd_soc_card_jack_new(card, init_cfg->pin_name, init_cfg->jack_mask, &sjack->jack);
	if (ret) {
		dev_err(dev, "Failed to create %s jack: %d\n", init_cfg->pin_name, ret);
		return ret;
	}

	dev_item->det_enable = 1;
	dev_item->jack_mask = init_cfg->jack_mask;
	dev_item->from_codec = 0;
	dev_item->gpio_desc = det;
	dev_item->cur_state = -1;
	dev_item->last_state = -1;
	dev_item->det_status = -1;
	dev_item->detect_flag = -1;

	pr_info("find %s pin success!\n", init_cfg->pin_name);
	return 0;
}

static int mic_button_jack_init(struct snd_soc_jack *jack)
{
	aml_snd_jack_set_key(jack->jack, SND_JACK_BTN_0, KEY_PLAYPAUSE);
	aml_snd_jack_set_key(jack->jack, SND_JACK_BTN_1, KEY_VOICECOMMAND);
	aml_snd_jack_set_key(jack->jack, SND_JACK_BTN_2, KEY_VOLUMEUP);
	aml_snd_jack_set_key(jack->jack, SND_JACK_BTN_3, KEY_VOLUMEDOWN);
	return 0;
}

int aml_card_init_all_jacks(struct snd_soc_card *card, const char *prefix)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);
	int i, ret;

	aml_hp_card = card;

	for (i = 0; i < JACK_DEV_NUM_MAX; i++) {
		const struct jack_init_cfg *cfg = &jack_init_table[i];
		struct aml_jack *sjack = &priv->jack_devs[i].jack;

		ret = aml_card_init_jack(card, sjack, cfg, prefix);
		if (ret) {
			pr_debug("[snd-soc]: %s init failed, ret=%d\n", cfg->pin_name, ret);
			continue;
		}
		if (cfg->type_id == JACK_IDX_HEADSET)
			mic_button_jack_init(&sjack->jack);
	}
	return 0;
}

void aml_card_cleanup_jacks(struct snd_soc_card *card)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

	jack_audio_stop_timer(priv);

	for (int i = 0; i < JACK_DEV_NUM_MAX; i++) {
		struct jack_dev_item *dev_item = &priv->jack_devs[i];
		struct aml_jack *sjack = &priv->jack_devs[i].jack;

		if (!IS_ERR(sjack->gpio.desc))
			snd_soc_jack_free_gpios(&sjack->jack, 1, &sjack->gpio);
		dev_item->det_enable = 0;
	}
}

void aml_card_jack_detect(struct snd_soc_card *card)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

	timer_setup(&priv->timer, jack_timer_func, 0);
	INIT_WORK(&priv->work, jack_work_func);
	jack_audio_start_timer(priv, msecs_to_jiffies(2500));
}

/*
 * Allow a codec (e.g. es8316) to supply headphone-insertion state to the
 * HEADSET jack when the sound-card node has no hs-det-gpios. Called from the
 * codec driver (es8389.ko) which depends on amlogic-snd-soc.ko.
 */
void aml_register_hp_state_get(bool (*fn)(void))
{
	aml_hp_state_get = fn;
	/* If the sound card is already probed, (re)create the HEADSET jack. */
	if (aml_hp_card) {
		struct aml_card_data *priv = snd_soc_card_get_drvdata(aml_hp_card);

		if (priv && !priv->jack_devs[JACK_IDX_HEADSET].det_enable) {
			aml_card_init_jack(aml_hp_card,
				&priv->jack_devs[JACK_IDX_HEADSET].jack,
				&jack_init_table[JACK_IDX_HEADSET], NULL);
			/* start polling timer if not already running */
			aml_card_jack_detect(aml_hp_card);
		}
	}
}
EXPORT_SYMBOL(aml_register_hp_state_get);

void aml_unregister_hp_state_get(void)
{
	aml_hp_state_get = NULL;
}
EXPORT_SYMBOL(aml_unregister_hp_state_get);
