/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-or-later
 */

#ifndef _SUN8I_HDMI_SND_H_
#define	_SUN8I_HDMI_SND_H_

struct sun8i_dw_hdmi;

/*
 * Give the HDMI device its sound child, after dw_hdmi_bind(). Returns 0 or a
 * negative Linux errno.
 */
int	sun8i_hdmi_snd_attach(struct sun8i_dw_hdmi *hdmi);
/* Before dw_hdmi_unbind(). */
void	sun8i_hdmi_snd_detach(struct sun8i_dw_hdmi *hdmi);

#endif /* _SUN8I_HDMI_SND_H_ */
