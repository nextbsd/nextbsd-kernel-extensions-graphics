/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/pinctrl/consumer.h>. dw-hdmi uses pin states only to free a stuck DDC
 * bus on boards that describe an "unwedge" state, and treats a failed lookup
 * as "this board has none". FreeBSD's fdt_pinctrl applies a device's default
 * state at attach, so no board needs more from here.
 */
#ifndef _LKPI_LINUX_PINCTRL_CONSUMER_H_
#define	_LKPI_LINUX_PINCTRL_CONSUMER_H_

#include <linux/err.h>
#include <linux/errno.h>

struct device;
struct pinctrl;
struct pinctrl_state;

static inline struct pinctrl *
devm_pinctrl_get(struct device *dev __unused)
{

	return (ERR_PTR(-ENODEV));
}

static inline struct pinctrl_state *
pinctrl_lookup_state(struct pinctrl *p __unused, const char *name __unused)
{

	return (ERR_PTR(-ENODEV));
}

static inline int
pinctrl_select_state(struct pinctrl *p __unused,
    struct pinctrl_state *s __unused)
{

	return (-ENODEV);
}

#endif /* _LKPI_LINUX_PINCTRL_CONSUMER_H_ */
