/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * sound/hdmi-codec.h (nextbsd-kernel-extensions-graphics#51).
 *
 * The ASoC HDMI codec interface. vc4_hdmi.c registers itself as an HDMI audio
 * codec so audio can be carried over the HDMI link.
 *
 * Types only, no implementation: there is no ASoC on FreeBSD. The sound(4)
 * driver in vc4_kms/vc4_hdmi_snd.c calls the codec callbacks directly and
 * fills struct hdmi_codec_params itself (#138), and so does
 * sun4i_kms/sun8i_hdmi_snd.c for dw-hdmi; the ops/pdata structures stay
 * for upstream's ASoC code, which is not built.
 *
 * Structure layouts follow upstream.
 */
#ifndef _LINUXKPI_SOUND_HDMI_CODEC_H_
#define	_LINUXKPI_SOUND_HDMI_CODEC_H_

#include <linux/types.h>
#include <linux/hdmi.h>

struct device;
struct snd_soc_component;
struct snd_soc_dai;
struct snd_pcm_substream;

struct hdmi_codec_daifmt {
	enum {
		HDMI_I2S,
		HDMI_RIGHT_J,
		HDMI_LEFT_J,
		HDMI_DSP_A,
		HDMI_DSP_B,
		HDMI_AC97,
		HDMI_SPDIF,
	} fmt;
	unsigned int	bit_clk_inv:1;
	unsigned int	frame_clk_inv:1;
	unsigned int	bit_clk_provider:1;
	unsigned int	frame_clk_provider:1;
	unsigned int	bit_fmt;
};

/*
 * The IEC 60958 channel status and the CEA-861 audio infoframe, which the
 * prepare callback reads (nextbsd-kernel-extensions-graphics#138: the sound(4)
 * driver fills them in instead of hdmi-codec).
 */
#define	IEC958_AES0_NONAUDIO	(1 << 1)

struct snd_aes_iec958 {
	unsigned char	status[24];
	unsigned char	subcode[147];
	unsigned char	pad;
	unsigned char	dig_subframe[4];
};

struct hdmi_codec_params {
	struct hdmi_audio_infoframe cea;
	struct snd_aes_iec958 iec;
	unsigned int	sample_rate;
	unsigned int	sample_width;
	unsigned int	channels;
};

typedef void (*hdmi_codec_plugged_cb)(struct device *dev, bool plugged);

struct hdmi_codec_ops {
	int  (*audio_startup)(struct device *dev, void *data);
	int  (*hw_params)(struct device *dev, void *data,
	     struct hdmi_codec_daifmt *fmt, struct hdmi_codec_params *hparms);
	int  (*prepare)(struct device *dev, void *data,
	     struct hdmi_codec_daifmt *fmt, struct hdmi_codec_params *hparms);
	void (*audio_shutdown)(struct device *dev, void *data);
	int  (*mute_stream)(struct device *dev, void *data, bool enable, int direction);
	int  (*get_eld)(struct device *dev, void *data, uint8_t *buf, size_t len);
	int  (*get_dai_id)(struct snd_soc_component *comment, void *data);
	int  (*hook_plugged_cb)(struct device *dev, void *data,
	     hdmi_codec_plugged_cb fn, struct device *codec_dev);
};

struct hdmi_codec_pdata {
	const struct hdmi_codec_ops	*ops;
	uint			i2s:1;
	uint			no_i2s_playback:1;
	uint			no_i2s_capture:1;
	uint			spdif:1;
	uint			no_spdif_playback:1;
	uint			no_spdif_capture:1;
	int			max_i2s_channels;
	void			*data;
};

#endif /* _LINUXKPI_SOUND_HDMI_CODEC_H_ */
