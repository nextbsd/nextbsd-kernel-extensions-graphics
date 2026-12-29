/* SPDX-License-Identifier: GPL-2.0 */
#ifndef DW_HDMI_AUDIO_H
#define DW_HDMI_AUDIO_H

struct dw_hdmi;

struct dw_hdmi_audio_data {
	phys_addr_t phys;
	void __iomem *base;
	int irq;
	struct dw_hdmi *hdmi;
	u8 *(*get_eld)(struct dw_hdmi *hdmi);
};

struct dw_hdmi_i2s_audio_data {
	struct dw_hdmi *hdmi;

	void (*write)(struct dw_hdmi *hdmi, u8 val, int offset);
	u8 (*read)(struct dw_hdmi *hdmi, int offset);
	u8 *(*get_eld)(struct dw_hdmi *hdmi);
};

#ifdef __FreeBSD__
/* DEVIATION: for sun4i_kms/sun8i_hdmi_snd.c, see dw-hdmi-i2s-audio.c. */
struct hdmi_codec_ops;
extern const struct hdmi_codec_ops dw_hdmi_i2s_ops;

/* NULL if the transmitter has no I2S input. */
struct dw_hdmi_i2s_audio_data *dw_hdmi_get_i2s_audio(struct dw_hdmi *hdmi);
/* False, with eld untouched, while no sink takes sound. */
bool dw_hdmi_get_audio_sink(struct dw_hdmi *hdmi, u8 *eld);
#endif

#endif
