// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pid.h>
#include <linux/slab.h>
#include <sound/core.h>
#include <sound/pcm.h>
#ifdef CONFIG_SND_RAWMIDI
#include <sound/rawmidi.h>
#endif
#ifdef CONFIG_SND_COMPRESS_OFFLOAD
#include <sound/compress_driver.h>
#endif

#include "pcm_status_sysfs.h"

#define AML_ASOUND_CLASS_NAME	"aml_asound"

struct aml_asound_attr {
	struct list_head list;
	struct device_attribute dev_attr;
	ssize_t (*show)(void *priv, char *buf, size_t size);
	void *priv;
	char name[32];
};

struct aml_asound_dev {
	struct list_head list;
	struct device *dev;
	int card_num;
	struct list_head attrs;
};

/* duplicated from sound/core/pcm.c (CONFIG_SND_VERBOSE_PROCFS tables) */
static const char * const aml_pcm_stream_names[] = {
	[SNDRV_PCM_STREAM_PLAYBACK] = "PLAYBACK",
	[SNDRV_PCM_STREAM_CAPTURE] = "CAPTURE",
};

static const char * const aml_pcm_state_names[] = {
	[SNDRV_PCM_STATE_OPEN] = "OPEN",
	[SNDRV_PCM_STATE_SETUP] = "SETUP",
	[SNDRV_PCM_STATE_PREPARED] = "PREPARED",
	[SNDRV_PCM_STATE_RUNNING] = "RUNNING",
	[SNDRV_PCM_STATE_XRUN] = "XRUN",
	[SNDRV_PCM_STATE_DRAINING] = "DRAINING",
	[SNDRV_PCM_STATE_PAUSED] = "PAUSED",
	[SNDRV_PCM_STATE_SUSPENDED] = "SUSPENDED",
	[SNDRV_PCM_STATE_DISCONNECTED] = "DISCONNECTED",
};

static const char * const aml_pcm_access_names[] = {
	[SNDRV_PCM_ACCESS_MMAP_INTERLEAVED] = "MMAP_INTERLEAVED",
	[SNDRV_PCM_ACCESS_MMAP_NONINTERLEAVED] = "MMAP_NONINTERLEAVED",
	[SNDRV_PCM_ACCESS_MMAP_COMPLEX] = "MMAP_COMPLEX",
	[SNDRV_PCM_ACCESS_RW_INTERLEAVED] = "RW_INTERLEAVED",
	[SNDRV_PCM_ACCESS_RW_NONINTERLEAVED] = "RW_NONINTERLEAVED",
};

static const char * const aml_pcm_subformat_names[] = {
	[SNDRV_PCM_SUBFORMAT_STD] = "STD",
	[SNDRV_PCM_SUBFORMAT_MSBITS_MAX] = "MSBITS_MAX",
	[SNDRV_PCM_SUBFORMAT_MSBITS_20] = "MSBITS_20",
	[SNDRV_PCM_SUBFORMAT_MSBITS_24] = "MSBITS_24",
};

static const char * const aml_pcm_tstamp_mode_names[] = {
	[SNDRV_PCM_TSTAMP_NONE] = "NONE",
	[SNDRV_PCM_TSTAMP_ENABLE] = "ENABLE",
};

/*
 * Local copy of snd_pcm_format_name() — avoid KMI symbol snd_pcm_format_name
 * which is not available to unsigned vendor modules.
 */
static const char * const aml_pcm_format_names[] = {
	[SNDRV_PCM_FORMAT_S8] = "S8",
	[SNDRV_PCM_FORMAT_U8] = "U8",
	[SNDRV_PCM_FORMAT_S16_LE] = "S16_LE",
	[SNDRV_PCM_FORMAT_S16_BE] = "S16_BE",
	[SNDRV_PCM_FORMAT_U16_LE] = "U16_LE",
	[SNDRV_PCM_FORMAT_U16_BE] = "U16_BE",
	[SNDRV_PCM_FORMAT_S24_LE] = "S24_LE",
	[SNDRV_PCM_FORMAT_S24_BE] = "S24_BE",
	[SNDRV_PCM_FORMAT_U24_LE] = "U24_LE",
	[SNDRV_PCM_FORMAT_U24_BE] = "U24_BE",
	[SNDRV_PCM_FORMAT_S32_LE] = "S32_LE",
	[SNDRV_PCM_FORMAT_S32_BE] = "S32_BE",
	[SNDRV_PCM_FORMAT_U32_LE] = "U32_LE",
	[SNDRV_PCM_FORMAT_U32_BE] = "U32_BE",
	[SNDRV_PCM_FORMAT_FLOAT_LE] = "FLOAT_LE",
	[SNDRV_PCM_FORMAT_FLOAT_BE] = "FLOAT_BE",
	[SNDRV_PCM_FORMAT_FLOAT64_LE] = "FLOAT64_LE",
	[SNDRV_PCM_FORMAT_FLOAT64_BE] = "FLOAT64_BE",
	[SNDRV_PCM_FORMAT_IEC958_SUBFRAME_LE] = "IEC958_SUBFRAME_LE",
	[SNDRV_PCM_FORMAT_IEC958_SUBFRAME_BE] = "IEC958_SUBFRAME_BE",
	[SNDRV_PCM_FORMAT_MU_LAW] = "MU_LAW",
	[SNDRV_PCM_FORMAT_A_LAW] = "A_LAW",
	[SNDRV_PCM_FORMAT_IMA_ADPCM] = "IMA_ADPCM",
	[SNDRV_PCM_FORMAT_MPEG] = "MPEG",
	[SNDRV_PCM_FORMAT_GSM] = "GSM",
	[SNDRV_PCM_FORMAT_SPECIAL] = "SPECIAL",
	[SNDRV_PCM_FORMAT_S24_3LE] = "S24_3LE",
	[SNDRV_PCM_FORMAT_S24_3BE] = "S24_3BE",
	[SNDRV_PCM_FORMAT_U24_3LE] = "U24_3LE",
	[SNDRV_PCM_FORMAT_U24_3BE] = "U24_3BE",
	[SNDRV_PCM_FORMAT_S20_3LE] = "S20_3LE",
	[SNDRV_PCM_FORMAT_S20_3BE] = "S20_3BE",
	[SNDRV_PCM_FORMAT_U20_3LE] = "U20_3LE",
	[SNDRV_PCM_FORMAT_U20_3BE] = "U20_3BE",
	[SNDRV_PCM_FORMAT_S18_3LE] = "S18_3LE",
	[SNDRV_PCM_FORMAT_S18_3BE] = "S18_3BE",
	[SNDRV_PCM_FORMAT_U18_3LE] = "U18_3LE",
	[SNDRV_PCM_FORMAT_U18_3BE] = "U18_3BE",
	[SNDRV_PCM_FORMAT_G723_24] = "G723_24",
	[SNDRV_PCM_FORMAT_G723_24_1B] = "G723_24_1B",
	[SNDRV_PCM_FORMAT_G723_40] = "G723_40",
	[SNDRV_PCM_FORMAT_G723_40_1B] = "G723_40_1B",
	[SNDRV_PCM_FORMAT_DSD_U8] = "DSD_U8",
	[SNDRV_PCM_FORMAT_DSD_U16_LE] = "DSD_U16_LE",
	[SNDRV_PCM_FORMAT_DSD_U32_LE] = "DSD_U32_LE",
	[SNDRV_PCM_FORMAT_DSD_U16_BE] = "DSD_U16_BE",
	[SNDRV_PCM_FORMAT_DSD_U32_BE] = "DSD_U32_BE",
	[SNDRV_PCM_FORMAT_S20_LE] = "S20_LE",
	[SNDRV_PCM_FORMAT_S20_BE] = "S20_BE",
	[SNDRV_PCM_FORMAT_U20_LE] = "U20_LE",
	[SNDRV_PCM_FORMAT_U20_BE] = "U20_BE",
};

static LIST_HEAD(aml_asound_devs);
static DEFINE_MUTEX(aml_asound_mutex);
static struct class *aml_asound_class;

static const char *aml_pcm_state_name(snd_pcm_state_t state)
{
	if (state >= ARRAY_SIZE(aml_pcm_state_names) ||
	    !aml_pcm_state_names[state])
		return "UNKNOWN";
	return aml_pcm_state_names[state];
}

static const char *aml_pcm_access_name(snd_pcm_access_t access)
{
	if ((__force int)access >= ARRAY_SIZE(aml_pcm_access_names) ||
	    !aml_pcm_access_names[(__force int)access])
		return "UNKNOWN";
	return aml_pcm_access_names[(__force int)access];
}

static const char *aml_pcm_subformat_name(snd_pcm_subformat_t subformat)
{
	if ((__force int)subformat >= ARRAY_SIZE(aml_pcm_subformat_names) ||
	    !aml_pcm_subformat_names[(__force int)subformat])
		return "UNKNOWN";
	return aml_pcm_subformat_names[(__force int)subformat];
}

static const char *aml_pcm_tstamp_mode_name(int mode)
{
	if (mode >= ARRAY_SIZE(aml_pcm_tstamp_mode_names) ||
	    !aml_pcm_tstamp_mode_names[mode])
		return "UNKNOWN";
	return aml_pcm_tstamp_mode_names[mode];
}

static const char *aml_pcm_format_name(snd_pcm_format_t format)
{
	unsigned int format_num = (__force unsigned int)format;

	if (format_num >= ARRAY_SIZE(aml_pcm_format_names) ||
	    !aml_pcm_format_names[format_num])
		return "Unknown";
	return aml_pcm_format_names[format_num];
}

static snd_pcm_uframes_t aml_pcm_avail(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;

	if (!runtime)
		return 0;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		return snd_pcm_playback_avail(runtime);
	return snd_pcm_capture_avail(runtime);
}

static snd_pcm_uframes_t aml_pcm_calc_delay(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	snd_pcm_uframes_t delay;

	if (!runtime)
		return 0;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		delay = snd_pcm_playback_hw_avail(runtime);
	else
		delay = snd_pcm_capture_avail(runtime);

	return delay + runtime->delay;
}

static int aml_pcm_info_format(struct snd_pcm_substream *substream,
			       char *buf, size_t size)
{
	struct snd_pcm *pcm = substream->pcm;
	struct snd_pcm_str *pstr = substream->pstr;

	return scnprintf(buf, size,
			 "card: %d\n"
			 "device: %d\n"
			 "subdevice: %d\n"
			 "stream: %s\n"
			 "id: %s\n"
			 "name: %s\n"
			 "subname: %s\n"
			 "class: %d\n"
			 "subclass: %d\n"
			 "subdevices_count: %d\n"
			 "subdevices_avail: %d\n",
			 pcm->card->number,
			 pcm->device,
			 substream->number,
			 aml_pcm_stream_names[substream->stream],
			 pcm->id,
			 pcm->name,
			 substream->name,
			 pcm->dev_class,
			 pcm->dev_subclass,
			 pstr->substream_count,
			 pstr->substream_count - pstr->substream_opened);
}

static ssize_t aml_show_card_id(void *priv, char *buf, size_t size)
{
	struct snd_card *card = priv;

	return scnprintf(buf, size, "%s\n", card->id);
}

static ssize_t aml_show_pcm_info(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;

	return aml_pcm_info_format(substream, buf, size);
}

static ssize_t aml_show_pcm_hw_params(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;
	struct snd_pcm_runtime *runtime;
	int len = 0;

	mutex_lock(&substream->pcm->open_mutex);
	runtime = substream->runtime;
	if (!runtime) {
		len = scnprintf(buf, size, "closed\n");
		goto unlock;
	}
	if (runtime->state == SNDRV_PCM_STATE_OPEN) {
		len = scnprintf(buf, size, "no setup\n");
		goto unlock;
	}

	len += scnprintf(buf + len, size - len, "access: %s\n",
			   aml_pcm_access_name(runtime->access));
	len += scnprintf(buf + len, size - len, "format: %s\n",
			   aml_pcm_format_name(runtime->format));
	len += scnprintf(buf + len, size - len, "subformat: %s\n",
			   aml_pcm_subformat_name(runtime->subformat));
	len += scnprintf(buf + len, size - len, "channels: %u\n",
			   runtime->channels);
	len += scnprintf(buf + len, size - len, "rate: %u (%u/%u)\n",
			   runtime->rate, runtime->rate_num, runtime->rate_den);
	len += scnprintf(buf + len, size - len, "period_size: %lu\n",
			   runtime->period_size);
	len += scnprintf(buf + len, size - len, "buffer_size: %lu\n",
			   runtime->buffer_size);
unlock:
	mutex_unlock(&substream->pcm->open_mutex);
	return len;
}

static ssize_t aml_show_pcm_sw_params(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;
	struct snd_pcm_runtime *runtime;
	int len = 0;

	mutex_lock(&substream->pcm->open_mutex);
	runtime = substream->runtime;
	if (!runtime) {
		len = scnprintf(buf, size, "closed\n");
		goto unlock;
	}
	if (runtime->state == SNDRV_PCM_STATE_OPEN) {
		len = scnprintf(buf, size, "no setup\n");
		goto unlock;
	}
	if (!runtime->control) {
		len = scnprintf(buf, size, "no control\n");
		goto unlock;
	}

	len += scnprintf(buf + len, size - len, "tstamp_mode: %s\n",
			 aml_pcm_tstamp_mode_name(runtime->tstamp_mode));
	len += scnprintf(buf + len, size - len, "period_step: %u\n",
			 runtime->period_step);
	len += scnprintf(buf + len, size - len, "avail_min: %lu\n",
			 runtime->control->avail_min);
	len += scnprintf(buf + len, size - len, "start_threshold: %lu\n",
			 runtime->start_threshold);
	len += scnprintf(buf + len, size - len, "stop_threshold: %lu\n",
			 runtime->stop_threshold);
	len += scnprintf(buf + len, size - len, "silence_threshold: %lu\n",
			 runtime->silence_threshold);
	len += scnprintf(buf + len, size - len, "silence_size: %lu\n",
			 runtime->silence_size);
	len += scnprintf(buf + len, size - len, "boundary: %lu\n",
			 runtime->boundary);
unlock:
	mutex_unlock(&substream->pcm->open_mutex);
	return len;
}

static ssize_t aml_show_pcm_status(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;
	struct snd_pcm_runtime *runtime;
	snd_pcm_uframes_t avail, delay, avail_max;
	snd_pcm_state_t state;
	s64 trigger_sec, trigger_nsec;
	s64 tstamp_sec, tstamp_nsec;
	int len = 0;

	mutex_lock(&substream->pcm->open_mutex);
	runtime = substream->runtime;
	if (!runtime) {
		len = scnprintf(buf, size, "closed\n");
		goto unlock;
	}

	state = runtime->state;
	trigger_sec = runtime->trigger_tstamp.tv_sec;
	trigger_nsec = runtime->trigger_tstamp.tv_nsec;
	tstamp_sec = 0;
	tstamp_nsec = 0;

	if (state != SNDRV_PCM_STATE_OPEN) {
		if (runtime->status &&
		    snd_pcm_running(substream) &&
		    runtime->tstamp_mode == SNDRV_PCM_TSTAMP_ENABLE) {
			tstamp_sec = runtime->status->tstamp.tv_sec;
			tstamp_nsec = runtime->status->tstamp.tv_nsec;
		}
	}

	avail = aml_pcm_avail(substream);
	delay = snd_pcm_running(substream) ? aml_pcm_calc_delay(substream) : 0;
	avail_max = runtime->avail_max;
	runtime->avail_max = 0;
	runtime->overrange = 0;

	len += scnprintf(buf + len, size - len, "state: %s\n",
			 aml_pcm_state_name(state));
	/* pid_nr() is inline; avoid KMI symbol pid_vnr() */
	len += scnprintf(buf + len, size - len, "owner_pid   : %d\n",
			 pid_nr(substream->pid));
	len += scnprintf(buf + len, size - len, "trigger_time: %lld.%09lld\n",
			 trigger_sec, trigger_nsec);
	len += scnprintf(buf + len, size - len, "tstamp      : %lld.%09lld\n",
			 tstamp_sec, tstamp_nsec);
	len += scnprintf(buf + len, size - len, "delay       : %ld\n",
			 (long)delay);
	len += scnprintf(buf + len, size - len, "avail       : %ld\n",
			 (long)avail);
	len += scnprintf(buf + len, size - len, "avail_max   : %ld\n",
			 (long)avail_max);
	len += scnprintf(buf + len, size - len, "-----\n");
	if (runtime->status)
		len += scnprintf(buf + len, size - len, "hw_ptr      : %ld\n",
				 (long)runtime->status->hw_ptr);
	else
		len += scnprintf(buf + len, size - len, "hw_ptr      : N/A\n");
	if (runtime->control)
		len += scnprintf(buf + len, size - len, "appl_ptr    : %ld\n",
				 (long)runtime->control->appl_ptr);
	else
		len += scnprintf(buf + len, size - len, "appl_ptr    : N/A\n");
#ifdef CONFIG_SND_PCM_XRUN_DEBUG
	len += scnprintf(buf + len, size - len, "xrun_counter: %d\n",
			 substream->xrun_counter);
#endif
unlock:
	mutex_unlock(&substream->pcm->open_mutex);
	return len;
}

static ssize_t aml_asound_attr_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	struct aml_asound_attr *a = container_of(attr, struct aml_asound_attr,
						 dev_attr);

	if (!a->show)
		return -ENOENT;

	return a->show(a->priv, buf, PAGE_SIZE);
}

static void aml_asound_device_release(struct device *dev)
{
	kfree(dev);
}

/*
 * Only top-level card devices are registered to class aml_asound.
 * Child devices (pcm/sub/midi/compr) are plain devices under their parent so
 * short names like "sub0" can exist under different pcm nodes without
 * colliding in /sys/class/aml_asound/.
 */
static struct aml_asound_dev *aml_asound_dev_create(struct device *parent,
						    int card_num,
						    const char *name)
{
	struct aml_asound_dev *adev;
	int ret;

	adev = kzalloc(sizeof(*adev), GFP_KERNEL);
	if (!adev)
		return NULL;

	INIT_LIST_HEAD(&adev->attrs);
	adev->card_num = card_num;

	if (!parent) {
		adev->dev = device_create(aml_asound_class, NULL, MKDEV(0, 0),
					  NULL, "%s", name);
		if (IS_ERR(adev->dev)) {
			kfree(adev);
			return NULL;
		}
	} else {
		adev->dev = kzalloc(sizeof(*adev->dev), GFP_KERNEL);
		if (!adev->dev) {
			kfree(adev);
			return NULL;
		}

		device_initialize(adev->dev);
		adev->dev->parent = parent;
		adev->dev->release = aml_asound_device_release;
		dev_set_name(adev->dev, "%s", name);

		ret = device_add(adev->dev);
		if (ret) {
			put_device(adev->dev);
			kfree(adev);
			return NULL;
		}
	}

	list_add_tail(&adev->list, &aml_asound_devs);
	return adev;
}

static int aml_asound_add_attr(struct aml_asound_dev *adev, const char *name,
			       ssize_t (*show)(void *, char *, size_t),
			       void *priv)
{
	struct aml_asound_attr *a;
	int ret;

	a = kzalloc(sizeof(*a), GFP_KERNEL);
	if (!a)
		return -ENOMEM;

	strscpy(a->name, name, sizeof(a->name));
	a->dev_attr.attr.name = a->name;
	a->dev_attr.attr.mode = 0444;
	a->dev_attr.show = aml_asound_attr_show;
	a->show = show;
	a->priv = priv;

	sysfs_attr_init(&a->dev_attr.attr);

	ret = device_create_file(adev->dev, &a->dev_attr);
	if (ret) {
		kfree(a);
		return ret;
	}

	list_add_tail(&a->list, &adev->attrs);
	return 0;
}

static ssize_t aml_show_pcm_prealloc(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;

	return scnprintf(buf, size, "%lu\n",
			 (unsigned long)substream->dma_buffer.bytes / 1024);
}

static ssize_t aml_show_pcm_prealloc_max(void *priv, char *buf, size_t size)
{
	struct snd_pcm_substream *substream = priv;

	return scnprintf(buf, size, "%lu\n",
			 (unsigned long)substream->dma_max / 1024);
}

#ifdef CONFIG_SND_PCM_XRUN_DEBUG
static ssize_t aml_show_pcm_xrun_debug(void *priv, char *buf, size_t size)
{
	struct snd_pcm_str *pstr = priv;

	return scnprintf(buf, size, "%u\n", pstr->xrun_debug);
}
#endif

#ifdef CONFIG_SND_RAWMIDI
static ssize_t aml_show_rawmidi_info(void *priv, char *buf, size_t size)
{
	struct snd_rawmidi *rmidi = priv;
	struct snd_rawmidi_substream *substream;
	int len = 0;

	len += scnprintf(buf + len, size - len, "%s\n\n", rmidi->name);

	mutex_lock(&rmidi->open_mutex);
	if (rmidi->info_flags & SNDRV_RAWMIDI_INFO_OUTPUT) {
		list_for_each_entry(substream,
				    &rmidi->streams[SNDRV_RAWMIDI_STREAM_OUTPUT].substreams,
				    list) {
			len += scnprintf(buf + len, size - len,
					 "Output %d\n"
					 "  Tx bytes     : %lu\n",
					 substream->number,
					 (unsigned long)substream->bytes);
		}
	}
	if (rmidi->info_flags & SNDRV_RAWMIDI_INFO_INPUT) {
		list_for_each_entry(substream,
				    &rmidi->streams[SNDRV_RAWMIDI_STREAM_INPUT].substreams,
				    list) {
			len += scnprintf(buf + len, size - len,
					 "Input %d\n"
					 "  Rx bytes     : %lu\n",
					 substream->number,
					 (unsigned long)substream->bytes);
		}
	}
	mutex_unlock(&rmidi->open_mutex);

	return len;
}

static int aml_asound_register_rawmidi(struct aml_asound_dev *card_dev,
				       struct snd_rawmidi *rmidi)
{
	struct aml_asound_dev *midi_dev;
	char name[16];
	int ret;

	scnprintf(name, sizeof(name), "midi%d", rmidi->device);
	midi_dev = aml_asound_dev_create(card_dev->dev, card_dev->card_num, name);
	if (!midi_dev)
		return -ENOMEM;

	ret = aml_asound_add_attr(midi_dev, "info", aml_show_rawmidi_info, rmidi);
	return ret;
}
#endif

#ifdef CONFIG_SND_COMPRESS_OFFLOAD
static ssize_t aml_show_compr_info(void *priv, char *buf, size_t size)
{
	struct snd_compr *compr = priv;

	return scnprintf(buf, size,
			 "card: %d\n"
			 "device: %d\n"
			 "stream: %s\n",
			 compr->card->number,
			 compr->device,
			 compr->direction == SND_COMPRESS_PLAYBACK ?
				"PLAYBACK" : "CAPTURE");
}

static int aml_asound_register_compr(struct aml_asound_dev *card_dev,
				     struct snd_compr *compr)
{
	struct aml_asound_dev *compr_dev;
	char name[16];
	int ret;

	scnprintf(name, sizeof(name), "compr%d", compr->device);
	compr_dev = aml_asound_dev_create(card_dev->dev, card_dev->card_num,
					  name);
	if (!compr_dev)
		return -ENOMEM;

	ret = aml_asound_add_attr(compr_dev, "info", aml_show_compr_info, compr);
	return ret;
}
#endif

static void aml_asound_dev_free_attrs(struct aml_asound_dev *adev)
{
	struct aml_asound_attr *a, *tmp;

	list_for_each_entry_safe(a, tmp, &adev->attrs, list) {
		device_remove_file(adev->dev, &a->dev_attr);
		list_del(&a->list);
		kfree(a);
	}
}

static void aml_asound_dev_destroy(struct aml_asound_dev *adev)
{
	if (!adev)
		return;

	aml_asound_dev_free_attrs(adev);
	/*
	 * All class devices use MKDEV(0, 0), so device_destroy() cannot
	 * uniquely match them. Unregister by device pointer instead.
	 */
	if (adev->dev)
		device_unregister(adev->dev);
	kfree(adev);
}

static int aml_asound_register_pcm_substream(struct aml_asound_dev *pcm_dev,
					     struct snd_pcm_substream *substream)
{
	struct aml_asound_dev *sub_dev;
	char name[16];
	int ret;

	scnprintf(name, sizeof(name), "sub%d", substream->number);
	sub_dev = aml_asound_dev_create(pcm_dev->dev, pcm_dev->card_num, name);
	if (!sub_dev)
		return -ENOMEM;

	ret = aml_asound_add_attr(sub_dev, "info", aml_show_pcm_info, substream);
	if (ret)
		return ret;
	ret = aml_asound_add_attr(sub_dev, "hw_params", aml_show_pcm_hw_params,
				  substream);
	if (ret)
		return ret;
	ret = aml_asound_add_attr(sub_dev, "sw_params", aml_show_pcm_sw_params,
				  substream);
	if (ret)
		return ret;
	ret = aml_asound_add_attr(sub_dev, "status", aml_show_pcm_status,
				  substream);
	if (ret)
		return ret;
	ret = aml_asound_add_attr(sub_dev, "prealloc", aml_show_pcm_prealloc,
				  substream);
	if (ret)
		return ret;
	ret = aml_asound_add_attr(sub_dev, "prealloc_max",
				  aml_show_pcm_prealloc_max, substream);
	return ret;
}

static int aml_asound_register_pcm_stream(struct aml_asound_dev *card_dev,
					  struct snd_pcm *pcm, int stream)
{
	struct snd_pcm_str *pstr = &pcm->streams[stream];
	struct snd_pcm_substream *substream;
	struct aml_asound_dev *pcm_dev;
	char name[16];
	int ret;

	if (!pstr->substream)
		return 0;

	scnprintf(name, sizeof(name), "pcm%d%c", pcm->device,
		  stream == SNDRV_PCM_STREAM_PLAYBACK ? 'p' : 'c');
	pcm_dev = aml_asound_dev_create(card_dev->dev, card_dev->card_num, name);
	if (!pcm_dev)
		return -ENOMEM;

	ret = aml_asound_add_attr(pcm_dev, "info", aml_show_pcm_info,
				  pstr->substream);
	if (ret)
		return ret;
#ifdef CONFIG_SND_PCM_XRUN_DEBUG
	ret = aml_asound_add_attr(pcm_dev, "xrun_debug", aml_show_pcm_xrun_debug,
				  pstr);
	if (ret)
		return ret;
#endif
	for (substream = pstr->substream; substream; substream = substream->next) {
		ret = aml_asound_register_pcm_substream(pcm_dev, substream);
		if (ret)
			return ret;
	}

	return 0;
}

static int aml_asound_register_pcm(struct aml_asound_dev *card_dev,
				   struct snd_pcm *pcm)
{
	int stream, ret;

	if (pcm->internal)
		return 0;

	for (stream = 0; stream < 2; stream++) {
		ret = aml_asound_register_pcm_stream(card_dev, pcm, stream);
		if (ret)
			return ret;
	}

	return 0;
}

int aml_pcm_status_sysfs_register_card(struct snd_card *card)
{
	struct aml_asound_dev *card_dev;
	struct snd_device *sdev;
	char card_name[16];
	int ret;

	if (!card || !aml_asound_class)
		return 0;
	mutex_lock(&aml_asound_mutex);

	scnprintf(card_name, sizeof(card_name), "card%d", card->number);
	card_dev = aml_asound_dev_create(NULL, card->number, card_name);
	if (!card_dev) {
		mutex_unlock(&aml_asound_mutex);
		return -ENOMEM;
	}

	ret = aml_asound_add_attr(card_dev, "id", aml_show_card_id, card);
	if (ret)
		goto err;

	list_for_each_entry(sdev, &card->devices, list) {
		if (sdev->state != SNDRV_DEV_REGISTERED)
			continue;

		/* device_data may be NULL for some registered devices */
		if (!sdev->device_data)
			continue;
		switch (sdev->type) {
		case SNDRV_DEV_PCM:
			ret = aml_asound_register_pcm(card_dev, sdev->device_data);
			break;
#ifdef CONFIG_SND_RAWMIDI
		case SNDRV_DEV_RAWMIDI:
			ret = aml_asound_register_rawmidi(card_dev,
							  sdev->device_data);
			break;
#endif
#ifdef CONFIG_SND_COMPRESS_OFFLOAD
		case SNDRV_DEV_COMPRESS:
			ret = aml_asound_register_compr(card_dev,
							sdev->device_data);
			break;
#endif
		default:
			continue;
		}
		if (ret)
			goto err;
	}

	mutex_unlock(&aml_asound_mutex);
	return 0;

err:
	mutex_unlock(&aml_asound_mutex);
	aml_pcm_status_sysfs_unregister_card(card);
	return ret;
}

void aml_pcm_status_sysfs_unregister_card(struct snd_card *card)
{
	struct aml_asound_dev *dev, *tmp;

	if (!card || !aml_asound_class)
		return;

	mutex_lock(&aml_asound_mutex);

	list_for_each_entry_safe_reverse(dev, tmp, &aml_asound_devs, list) {
		if (dev->card_num != card->number)
			continue;

		list_del(&dev->list);
		aml_asound_dev_destroy(dev);
	}

	mutex_unlock(&aml_asound_mutex);
}

int aml_pcm_status_sysfs_init(void)
{
	aml_asound_class = class_create(AML_ASOUND_CLASS_NAME);
	if (IS_ERR(aml_asound_class))
		return PTR_ERR(aml_asound_class);

	return 0;
}

void aml_pcm_status_sysfs_exit(void)
{
	struct aml_asound_dev *dev, *tmp;

	mutex_lock(&aml_asound_mutex);

	list_for_each_entry_safe_reverse(dev, tmp, &aml_asound_devs, list) {
		list_del(&dev->list);
		aml_asound_dev_destroy(dev);
	}

	mutex_unlock(&aml_asound_mutex);

	if (aml_asound_class) {
		class_destroy(aml_asound_class);
		aml_asound_class = NULL;
	}
}
