/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <media/cec-notifier.h> as Linux has it without CONFIG_CEC_NOTIFIER: there is
 * no CEC framework here to tell about the connector.
 */
#ifndef _LINUXKPI_MEDIA_CEC_NOTIFIER_H_
#define	_LINUXKPI_MEDIA_CEC_NOTIFIER_H_

#include <linux/err.h>
#include <linux/types.h>
#include <media/cec.h>

struct cec_notifier;
struct drm_connector;

struct cec_connector_info {
	uint32_t	type;
};

static inline void
cec_fill_conn_info_from_drm(struct cec_connector_info *info,
    const struct drm_connector *connector __unused)
{

	info->type = 0;
}

static inline struct cec_notifier *
cec_notifier_conn_register(struct device *dev __unused,
    const char *port_name __unused,
    const struct cec_connector_info *info __unused)
{

	/* Linux's value: not NULL, which callers take for a failure. */
	return ((struct cec_notifier *)0xdeadfeed);
}

static inline void
cec_notifier_conn_unregister(struct cec_notifier *n __unused)
{
}

static inline void
cec_notifier_set_phys_addr(struct cec_notifier *n __unused,
    uint16_t pa __unused)
{
}

static inline void
cec_notifier_phys_addr_invalidate(struct cec_notifier *n __unused)
{
}

#endif /* _LINUXKPI_MEDIA_CEC_NOTIFIER_H_ */
