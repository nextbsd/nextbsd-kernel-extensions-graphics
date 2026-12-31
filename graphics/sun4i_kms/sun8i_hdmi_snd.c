/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-or-later
 */

/*
 * Sound as a function of the HDMI transmitter.
 *
 * On Linux dw-hdmi-i2s-audio.c registers its callbacks with ASoC's hdmi-codec,
 * and a sound card ties that to the I2S controller. There is no ASoC here.
 * This file stands in for hdmi-codec: it offers the same callbacks to a
 * sound(4) driver, through a "pcm" child of the HDMI device. The driver for
 * that child, with the I2S controller, is AwHDMIAudio.kext in
 * nextbsd-kernel-extensions; without it the child stays empty and the display
 * works as before.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/slab.h>

#include <drm/bridge/dw_hdmi.h>
#include <drm/drm_connector.h>
#include <drm/drm_eld.h>

#include <sound/hdmi-codec.h>

#include "dw-hdmi.h"
#include "dw-hdmi-audio.h"
#include "sun8i_dw_hdmi.h"

#include "aw_hdmi_snd.h"
#include "sun8i_hdmi_snd.h"

/* Linux has no name for it: the I2S clock was seen running. */
#define	HDMI_MC_LOCKONCLOCK_I2SCLK	0x08

SYSCTL_DECL(_hw_sun4i_kms);

struct sun8i_hdmi_snd {
	struct aw_hdmi_snd_args		args;
	device_t			child;
	struct device			*dev;
	struct dw_hdmi			*hdmi;
	struct dw_hdmi_i2s_audio_data	*audio;
	struct mtx			mtx;
	aw_hdmi_snd_changed_t		*changed;
	void				*changed_arg;
	struct sysctl_ctx_list		sysctl_ctx;
	int				force_audio;
};

/*
 * Starting is not enough: in some boots of a Pine A64+ the audio input
 * stayed deaf to the running I2S clock until it was reset once more, and the
 * monitor got no sound packets. Why is not known, so this asks the
 * transmitter: it measures CTS from the I2S clock, so that is 0 without one.
 */
static bool
sun8i_hdmi_snd_lock(struct sun8i_hdmi_snd *snd)
{
	uint8_t cts, eld[MAX_ELD_BYTES];
	bool forced;
	int resets;

	/* Without a monitor there may be no link clock to measure against. */
	if (!dw_hdmi_get_audio_sink(snd->hdmi, eld, &forced)) {
		return (false);
	}
	for (resets = 0; resets <= 10; resets++) {
		if (resets > 0) {
			snd->audio->write(snd->hdmi,
			    (uint8_t)~HDMI_MC_SWRSTZ_I2SSWRST_REQ,
			    HDMI_MC_SWRSTZ);
		}
		/* The bit tells of the past until it is written. */
		snd->audio->write(snd->hdmi, HDMI_MC_LOCKONCLOCK_I2SCLK,
		    HDMI_MC_LOCKONCLOCK);
		msleep(10);
		cts = snd->audio->read(snd->hdmi, HDMI_AUD_CTS1) |
		    snd->audio->read(snd->hdmi, HDMI_AUD_CTS2) |
		    (snd->audio->read(snd->hdmi, HDMI_AUD_CTS3) &
		    HDMI_AUD_CTS3_AUDCTS19_16_MASK);
		if (cts != 0 && (snd->audio->read(snd->hdmi,
		    HDMI_MC_LOCKONCLOCK) & HDMI_MC_LOCKONCLOCK_I2SCLK) != 0) {
			if (resets > 0) {
				dev_info(snd->dev,
				    "HDMI sound input runs after %d resets\n",
				    resets);
			}
			return (true);
		}
	}
	dev_err(snd->dev, "the HDMI sound input sees no I2S clock\n");
	return (false);
}

static int
sun8i_hdmi_snd_start(void *arg, uint32_t rate)
{
	struct sun8i_hdmi_snd *snd = arg;
	struct hdmi_codec_daifmt fmt;
	struct hdmi_codec_params params;
	int error;

	if (rate != 48000) {
		return (EINVAL);
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.fmt = HDMI_I2S;
	memset(&params, 0, sizeof(params));
	params.sample_rate = rate;
	params.sample_width = 16;
	params.channels = 2;
	/* IEC 60958 consumer channel status: 48 kHz, 16 bit. */
	params.iec.status[3] = 0x02;
	params.iec.status[4] = 0x02;

	/* First, because the FIFO reset only acts on a clocked audio block. */
	error = dw_hdmi_i2s_ops.audio_startup(snd->dev, snd->audio);
	if (error == 0) {
		error = dw_hdmi_i2s_ops.hw_params(snd->dev, snd->audio, &fmt,
		    &params);
		if (error != 0) {
			dw_hdmi_i2s_ops.audio_shutdown(snd->dev, snd->audio);
		}
	}
	if (error == 0 && sun8i_hdmi_snd_lock(snd)) {
		dw_hdmi_restart_for_audio(snd->hdmi);
		/* Its reset of the link clock can cost the input its lock. */
		(void)sun8i_hdmi_snd_lock(snd);
	}
	return (-error);
}

static void
sun8i_hdmi_snd_stop(void *arg)
{
	struct sun8i_hdmi_snd *snd = arg;

	dw_hdmi_i2s_ops.audio_shutdown(snd->dev, snd->audio);
}

static bool
sun8i_hdmi_snd_sink(void *arg, struct aw_hdmi_snd_sink *sink)
{
	struct sun8i_hdmi_snd *snd = arg;
	uint8_t eld[MAX_ELD_BYTES];
	const uint8_t *sad;
	bool forced;
	int i;

	memset(sink, 0, sizeof(*sink));
	if (!dw_hdmi_get_audio_sink(snd->hdmi, eld, &forced)) {
		return (false);
	}
	if (forced) {
		/* Nothing is known, so only what is really sent. */
		sink->forced = true;
		sink->channels = 2;
		sink->rates = AW_HDMI_SND_RATE_48000;
		sink->widths = AW_HDMI_SND_WIDTH_16;
		return (true);
	}
	/*
	 * CEA-861 basic audio, which every sink that takes sound at all has to
	 * play and which may be all its EDID says.
	 */
	sink->channels = 2;
	sink->rates = AW_HDMI_SND_RATE_32000 | AW_HDMI_SND_RATE_44100 |
	    AW_HDMI_SND_RATE_48000;
	sink->widths = AW_HDMI_SND_WIDTH_16;
	sad = drm_eld_sad(eld);
	if (sad == NULL) {
		return (true);
	}
	for (i = 0; i < drm_eld_sad_count(eld); i++, sad += 3) {
		/* Format 1 is PCM; the others are compressed. */
		if (((sad[0] >> 3) & 0x0f) != 1) {
			continue;
		}
		sink->channels = MAX(sink->channels, (sad[0] & 0x07) + 1);
		sink->rates |= sad[1] & (AW_HDMI_SND_RATE_32000 |
		    AW_HDMI_SND_RATE_44100 | AW_HDMI_SND_RATE_48000);
		sink->widths |= sad[2] & (AW_HDMI_SND_WIDTH_16 |
		    AW_HDMI_SND_WIDTH_20 | AW_HDMI_SND_WIDTH_24);
	}
	return (true);
}

static void
sun8i_hdmi_snd_hook(void *arg, aw_hdmi_snd_changed_t *changed,
    void *changed_arg)
{
	struct sun8i_hdmi_snd *snd = arg;

	/* The lock is held around the call, so none is left once this ends. */
	mtx_lock(&snd->mtx);
	snd->changed = changed;
	snd->changed_arg = changed_arg;
	mtx_unlock(&snd->mtx);
}

static uint8_t
sun8i_hdmi_snd_read(void *arg, uint32_t reg)
{
	struct sun8i_hdmi_snd *snd = arg;

	return (snd->audio->read(snd->hdmi, reg));
}

static const struct aw_hdmi_snd_ops sun8i_hdmi_snd_ops = {
	.start	= sun8i_hdmi_snd_start,
	.stop	= sun8i_hdmi_snd_stop,
	.sink	= sun8i_hdmi_snd_sink,
	.hook	= sun8i_hdmi_snd_hook,
	.read	= sun8i_hdmi_snd_read,
};

/*
 * dw-hdmi calls this with its own lock held whenever the output goes on or
 * off, which includes every change of mode.
 */
static void
sun8i_hdmi_snd_plugged(struct device *dev, bool plugged)
{
	struct sun8i_dw_hdmi *hdmi = dev_get_drvdata(dev);
	struct sun8i_hdmi_snd *snd = hdmi->snd;

	if (!plugged) {
		return;
	}
	mtx_lock(&snd->mtx);
	if (snd->changed != NULL) {
		snd->changed(snd->changed_arg);
	}
	mtx_unlock(&snd->mtx);
}

static int
sun8i_hdmi_snd_sysctl_force(SYSCTL_HANDLER_ARGS)
{
	struct sun8i_hdmi_snd *snd = arg1;
	int error, force;

	force = snd->force_audio;
	error = sysctl_handle_int(oidp, &force, 0, req);
	if (error != 0 || req->newptr == NULL) {
		return (error);
	}
	if (force != 0 && force != 1) {
		return (EINVAL);
	}
	snd->force_audio = force;
	dw_hdmi_set_force_audio(snd->hdmi, force != 0);
	return (0);
}

int
sun8i_hdmi_snd_attach(struct sun8i_dw_hdmi *hdmi)
{
	struct dw_hdmi_i2s_audio_data *audio;
	struct sun8i_hdmi_snd *snd;
	int error;

	audio = dw_hdmi_get_i2s_audio(hdmi->hdmi);
	if (audio == NULL) {
		dev_err(hdmi->dev, "no I2S input, so no HDMI sound\n");
		return (0);
	}
	snd = kzalloc(sizeof(*snd), GFP_KERNEL);
	if (snd == NULL) {
		return (-ENOMEM);
	}
	snd->dev = hdmi->dev;
	snd->hdmi = hdmi->hdmi;
	snd->audio = audio;
	snd->args.magic = AW_HDMI_SND_MAGIC;
	snd->args.version = AW_HDMI_SND_VERSION;
	snd->args.ops = &sun8i_hdmi_snd_ops;
	snd->args.hdmi = snd;
	mtx_init(&snd->mtx, "sun8i_hdmi_snd", NULL, MTX_DEF);
	hdmi->snd = snd;
	/* Before the first mode set, so that one already goes by it. */
	TUNABLE_INT_FETCH("hw.sun4i_kms.force_hdmi_audio", &snd->force_audio);
	snd->force_audio = snd->force_audio != 0;
	dw_hdmi_set_force_audio(snd->hdmi, snd->force_audio != 0);
	sysctl_ctx_init(&snd->sysctl_ctx);
	SYSCTL_ADD_PROC(&snd->sysctl_ctx,
	    SYSCTL_STATIC_CHILDREN(_hw_sun4i_kms), OID_AUTO,
	    "force_hdmi_audio", CTLTYPE_INT | CTLFLAG_RWTUN | CTLFLAG_NOFETCH |
	    CTLFLAG_MPSAFE, snd, 0, sun8i_hdmi_snd_sysctl_force, "I",
	    "1: HDMI signaling with sound even if the EDID does not offer it");
	dw_hdmi_i2s_ops.hook_plugged_cb(hdmi->dev, audio,
	    sun8i_hdmi_snd_plugged, hdmi->dev);

	bus_topo_lock();
	snd->child = device_add_child(hdmi->dev->bsddev, "pcm",
	    DEVICE_UNIT_ANY);
	if (snd->child == NULL) {
		bus_topo_unlock();
		sun8i_hdmi_snd_detach(hdmi);
		return (-ENOMEM);
	}
	device_set_ivars(snd->child, &snd->args);
	/*
	 * ENXIO: AwHDMIAudio is not loaded yet. The child stays, the kernel
	 * asks kextd for its driver, and newbus attaches that when it arrives.
	 * Any other error is the sound driver's, which has reported it, and no
	 * reason to go without a picture.
	 */
	error = device_probe_and_attach(snd->child);
	bus_topo_unlock();
	if (error != 0 && error != ENXIO) {
		dev_err(hdmi->dev, "no HDMI sound: %d\n", error);
	}
	return (0);
}

void
sun8i_hdmi_snd_detach(struct sun8i_dw_hdmi *hdmi)
{
	struct sun8i_hdmi_snd *snd = hdmi->snd;
	int error;

	if (snd == NULL) {
		return;
	}
	if (snd->child != NULL) {
		bus_topo_lock();
		error = device_delete_child(hdmi->dev->bsddev, snd->child);
		bus_topo_unlock();
		if (error != 0) {
			/* Still in use: better leaked than freed under it. */
			dev_err(hdmi->dev, "cannot remove the sound device: "
			    "%d\n", error);
			return;
		}
	}
	dw_hdmi_i2s_ops.hook_plugged_cb(hdmi->dev, snd->audio, NULL, NULL);
	sysctl_ctx_free(&snd->sysctl_ctx);
	hdmi->snd = NULL;
	mtx_destroy(&snd->mtx);
	kfree(snd);
}
