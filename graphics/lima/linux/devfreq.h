/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/devfreq.h> for lima only. LinuxKPI has no devfreq. The vendored
 * lima_devfreq.h embeds the governor's tuning struct by value and otherwise
 * only holds pointers, so an empty struct is all it takes. The entry points
 * are in lima_devfreq_none.c.
 */
#ifndef _LIMA_LINUX_DEVFREQ_H_
#define	_LIMA_LINUX_DEVFREQ_H_

struct devfreq_simple_ondemand_data {
};

#endif /* _LIMA_LINUX_DEVFREQ_H_ */
