/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/of_reserved_mem.h>. -ENODEV is Linux's own answer for a node without
 * a "memory-region" property, and callers go on without one. A node that has
 * the property is refused: its buffers would come from the wrong memory.
 */
#ifndef _LKPI_LINUX_OF_RESERVED_MEM_H_
#define	_LKPI_LINUX_OF_RESERVED_MEM_H_

#include <linux/errno.h>
#include <linux/of.h>

static inline int
of_reserved_mem_device_init(struct device *dev)
{

	if (of_property_read_bool(dev_of_node(dev), "memory-region")) {
		return (-EOPNOTSUPP);
	}
	return (-ENODEV);
}

static inline void
of_reserved_mem_device_release(struct device *dev __unused)
{
}

#endif /* _LKPI_LINUX_OF_RESERVED_MEM_H_ */
