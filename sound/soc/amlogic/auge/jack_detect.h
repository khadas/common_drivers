/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __AML_JACK_DETECT_H_
#define __AML_JACK_DETECT_H_

#include <linux/types.h>
#include <linux/gpio/consumer.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <sound/jack.h>

#define JACK_IDX_HP      0
#define JACK_IDX_MIC     1
#define JACK_IDX_HEADSET 2
#define JACK_DEV_NUM_MAX 3

struct jack_init_cfg {
	int type_id;
	const char *dt_gpio;
	const char *pin_name;
	const char *gpio_name;
	int jack_mask;
};

struct aml_jack {
	struct snd_soc_jack jack;
	struct snd_soc_jack_pin pin;
	struct snd_soc_jack_gpio gpio;
};

struct jack_dev_item {
	struct aml_jack jack;
	int jack_mask;
	bool det_enable;
	int cur_state;
	int last_state;
	int det_status;
	bool from_codec;
	int detect_flag;
	int type_id;
	struct gpio_desc *gpio_desc;
};

int aml_card_init_all_jacks(struct snd_soc_card *card, const char *prefix);
void aml_card_cleanup_jacks(struct snd_soc_card *card);
void aml_card_jack_detect(struct snd_soc_card *card);

/*
 * A codec registers a getter that returns the current headphone-insertion
 * state (true = inserted). Used by jack_detect when no hs-det-gpios exists.
 */
void aml_register_hp_state_get(bool (*fn)(void));
void aml_unregister_hp_state_get(void);

#endif
