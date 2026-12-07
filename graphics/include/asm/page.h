/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * asm/page.h (nextbsd/nextbsd#842).
 *
 * vmwgfx's device headers (device_include/vm_basic_types.h) and
 * vmwgfx_mksstat.h want PAGE_SIZE / PAGE_SHIFT / PAGE_MASK from here. LinuxKPI
 * has no asm/page.h; it defines those in linux/page.h.
 */
#ifndef _LINUXKPI_ASM_PAGE_H_
#define	_LINUXKPI_ASM_PAGE_H_

#include <linux/page.h>

#endif
