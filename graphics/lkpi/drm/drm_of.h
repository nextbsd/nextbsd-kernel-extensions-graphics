/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <drm/drm_of.h>: the part of the DRM device-tree helpers sun4i_kms uses.
 * drm-kmod ships an empty header, and drm.ko is built without CONFIG_OF.
 * Defining CONFIG_OF for one module is not an option: it changes the layout of
 * struct drm_bridge, which drm.ko shares.
 */
#ifndef _LKPI_DRM_DRM_OF_H_
#define	_LKPI_DRM_DRM_OF_H_

#include <linux/component.h>
#include <linux/err.h>
#include <linux/of_graph.h>

#define	drm_of_crtc_port_mask	LKPI_SYM(drm_of_crtc_port_mask)
#define	drm_of_find_possible_crtcs	LKPI_SYM(drm_of_find_possible_crtcs)
#define	drm_of_component_match_add	LKPI_SYM(drm_of_component_match_add)
#define	drm_of_find_panel_or_bridge	LKPI_SYM(drm_of_find_panel_or_bridge)

struct drm_bridge;
struct drm_device;
struct drm_panel;

uint32_t drm_of_crtc_port_mask(struct drm_device *dev,
	    struct device_node *port);
uint32_t drm_of_find_possible_crtcs(struct drm_device *dev,
	    struct device_node *port);
void	drm_of_component_match_add(struct device *master,
	    struct component_match **matchptr,
	    int (*compare)(struct device *, void *), struct device_node *node);
int	drm_of_find_panel_or_bridge(const struct device_node *np, int port,
	    int endpoint, struct drm_panel **panel, struct drm_bridge **bridge);

#endif /* _LKPI_DRM_DRM_OF_H_ */
