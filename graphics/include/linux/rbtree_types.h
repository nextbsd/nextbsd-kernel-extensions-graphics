/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * linux/rbtree_types.h (nextbsd/nextbsd#842).
 *
 * Linux split struct rb_node / rb_root out of rbtree.h so headers that only
 * embed one do not pull in the tree operations. LinuxKPI keeps both in
 * linux/rbtree.h and has no such split; vmwgfx_bo.h asks for the types-only
 * header by name.
 */
#ifndef _LINUXKPI_LINUX_RBTREE_TYPES_H_
#define	_LINUXKPI_LINUX_RBTREE_TYPES_H_

#include <linux/rbtree.h>

#endif
