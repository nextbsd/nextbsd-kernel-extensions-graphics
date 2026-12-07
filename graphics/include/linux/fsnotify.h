/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * linux/fsnotify.h (nextbsd/nextbsd#842).
 *
 * vmwgfx_stdu.c includes this and uses nothing from it (a leftover upstream).
 * Deliberately empty: FreeBSD has no fsnotify, and a header that declared
 * fsnotify_*() here would let a real caller compile and then do nothing.
 */
#ifndef _LINUXKPI_LINUX_FSNOTIFY_H_
#define	_LINUXKPI_LINUX_FSNOTIFY_H_

#endif
