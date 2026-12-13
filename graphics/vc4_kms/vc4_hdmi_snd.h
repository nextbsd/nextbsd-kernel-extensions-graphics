/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * The seam between vc4_hdmi.c (LinuxKPI) and the sound(4) driver for HDMI
 * audio (nextbsd-kernel-extensions-graphics#138). Plain C types only, so both
 * sides can include it: LinuxKPI and sound(4) headers do not mix in one
 * translation unit.
 */

#ifndef _VC4_HDMI_SND_H_
#define	_VC4_HDMI_SND_H_

#include <sys/types.h>

/*
 * Upstream's hdmi-codec callbacks in vc4_hdmi.c, called by the sound(4)
 * driver instead of by ASoC. They return 0 or a negative Linux errno.
 */
struct vc4_hdmi_snd_ops {
	int	(*startup)(void *hdmi);
	int	(*prepare)(void *hdmi, unsigned int rate, unsigned int channels,
		    const uint8_t *iec_status);
	void	(*shutdown)(void *hdmi);
	/* A sink is there and the link runs in HDMI mode, so it takes audio. */
	bool	(*has_sink)(void *hdmi);
};

struct vc4_hdmi_snd_args {
	void			*hdmi;
	const struct vc4_hdmi_snd_ops *ops;
	int			port;		/* "vc4 HDMI <port>" */
	uint64_t		mai_data;	/* bus address of HDMI_MAI_DATA */
};

/*
 * parent is the vc4_hdmi newbus device_t. Returns an opaque handle for
 * vc4_hdmi_snd_detach() and vc4_hdmi_snd_plugged(), or NULL.
 */
void	*vc4_hdmi_snd_attach(void *parent, const struct vc4_hdmi_snd_args *args);
void	vc4_hdmi_snd_detach(void *snd);

/* Called by the hotplug path; stops a running stream on unplug. */
void	vc4_hdmi_snd_plugged(void *snd, bool plugged);

#endif /* _VC4_HDMI_SND_H_ */
