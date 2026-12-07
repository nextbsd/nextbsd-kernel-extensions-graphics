/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * linux/hrtimer_types.h (nextbsd/nextbsd#842).
 *
 * The types-only half of Linux' hrtimer.h split. LinuxKPI defines
 * struct hrtimer in linux/hrtimer.h; vmwgfx_vkms.h embeds one in struct
 * vmw_display_unit and asks for the types header by name.
 */
#ifndef _LINUXKPI_LINUX_HRTIMER_TYPES_H_
#define	_LINUXKPI_LINUX_HRTIMER_TYPES_H_

#include <linux/hrtimer.h>

#endif
