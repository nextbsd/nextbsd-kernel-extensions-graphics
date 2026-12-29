/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * The seam between the owner of the A64's HDMI transmitter and the sound(4)
 * driver that feeds it.
 *
 * The same file is in nextbsd-kernel-extensions (AwHDMIAudio/src/), which has
 * the sound driver, and in nextbsd-kernel-extensions-graphics
 * (graphics/sun4i_kms/), whose display driver owns the transmitter. The two
 * kexts are built apart and share no symbols: the display driver adds a "pcm"
 * child to its HDMI device with a struct aw_hdmi_snd_args as ivars. Any change
 * here needs a new AW_HDMI_SND_VERSION, so that kexts which do not fit
 * together refuse each other instead of misreading the structures.
 */

#ifndef _AW_HDMI_SND_H_
#define	_AW_HDMI_SND_H_

#include <sys/types.h>

#define	AW_HDMI_SND_MAGIC	0x41574853	/* "AWHS" */
#define	AW_HDMI_SND_VERSION	2

/* Rates as in a CEA-861 short audio descriptor. */
#define	AW_HDMI_SND_RATE_32000	0x01
#define	AW_HDMI_SND_RATE_44100	0x02
#define	AW_HDMI_SND_RATE_48000	0x04
/* Sample widths as in a CEA-861 short audio descriptor for PCM. */
#define	AW_HDMI_SND_WIDTH_16	0x01
#define	AW_HDMI_SND_WIDTH_20	0x02
#define	AW_HDMI_SND_WIDTH_24	0x04

/* What the sink takes as PCM; all zero while it takes no sound. */
struct aw_hdmi_snd_sink {
	uint32_t	channels;
	uint32_t	rates;
	uint32_t	widths;
	/* The owner's word, not the sink's: its EDID offers no sound. */
	bool		forced;
};

typedef void aw_hdmi_snd_changed_t(void *arg);

/*
 * start, stop and sink may sleep. Errors are errno values.
 */
struct aw_hdmi_snd_ops {
	/*
	 * Make the transmitter take 16 bit stereo I2S, 64 bit clocks a frame,
	 * at the given rate. Bit and frame clock must be running. Calling it
	 * again sets everything up anew.
	 */
	int	(*start)(void *hdmi, uint32_t rate);
	void	(*stop)(void *hdmi);
	/* False while no sink takes sound; then *sink is all zero. */
	bool	(*sink)(void *hdmi, struct aw_hdmi_snd_sink *sink);
	/*
	 * Have changed(arg) called after each mode set, which calls for a new
	 * start. It must not sleep. NULL ends that, and once this returns no
	 * call is under way.
	 */
	void	(*hook)(void *hdmi, aw_hdmi_snd_changed_t *changed, void *arg);
	/* A DesignWare register, for reports about missing sound. */
	uint8_t	(*read)(void *hdmi, uint32_t reg);
};

struct aw_hdmi_snd_args {
	uint32_t			magic;
	uint32_t			version;
	const struct aw_hdmi_snd_ops	*ops;
	void				*hdmi;
};

#endif /* _AW_HDMI_SND_H_ */
