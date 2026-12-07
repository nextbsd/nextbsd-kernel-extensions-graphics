// SPDX-License-Identifier: BSD-2-Clause
/*
 * FreeBSD glue for the vendored vmwgfx driver (nextbsd/nextbsd#842).
 *
 * Two jobs:
 *
 * 1. The kld dependency graph. vmwgfx_drv.c carries the registration itself
 *    (LKPI_DRIVER_MODULE, as vboxvideo and bochs do), so no init/exit glue is
 *    needed here. Unlike those two there is NO drm_extra_helpers edge: vmwgfx
 *    uses none of simple-KMS, the VRAM GEM helper or the GEM framebuffer
 *    helper. It needs drm.ko, ttm.ko, and dmabuf.ko for the prime/sync_file
 *    paths (dma_buf_*, sync_file_create, dma_fence_*).
 *
 * 2. The entry points of the one vendored file this module does not compile,
 *    vmwgfx_msg.c -- the VMware "backdoor" RPC channel and mksGuestStats. See
 *    the Makefile for why it is left out. Every stub answers the way the Linux
 *    code answers once vmw_disable_backdoor() has run, which the driver does
 *    by itself on any hypervisor that is not VMware; so on VirtualBox the
 *    behaviour is the same as upstream's, and on a real VMware host what is
 *    lost is the host-side log line, the guestinfo query vmwgfx_vkms.c makes
 *    (it then leaves the simulated vblank off, as it does when the host has
 *    no such key), and the MSG/MKSSTAT ioctls.
 *
 * The hw.vmwgfx sysctl node is declared in vmwgfx_drv.c, not here: linuxkpi's
 * moduleparam.h expands the driver's tunables in whichever TU declares them.
 */
#include <linux/module.h>
#include <linux/errno.h>

#include "vmwgfx_drv.h"

MODULE_DEPEND(vmwgfx, drmn, 2, 2, 2);
MODULE_DEPEND(vmwgfx, ttm, 1, 1, 1);
MODULE_DEPEND(vmwgfx, dmabuf, 1, 1, 1);
MODULE_DEPEND(vmwgfx, linuxkpi, 1, 1, 1);

/* --- vmwgfx_msg.c: host messaging ---------------------------------------- */

void
vmw_disable_backdoor(void)
{
	/* Nothing to disable: this build has no backdoor at all. */
}

int
vmw_host_get_guestinfo(const char *guest_info_param __unused,
    char *buffer __unused, size_t *length __unused)
{
	/* What upstream returns when vmw_msg_enabled is 0. */
	return (-ENODEV);
}

int
vmw_host_printf(const char *fmt __unused, ...)
{
	/* What upstream returns when vmw_msg_enabled is 0. */
	return (-ENODEV);
}

int
vmw_msg_ioctl(struct drm_device *dev __unused, void *data __unused,
    struct drm_file *file_priv __unused)
{
	/* Upstream: vmw_open_channel() fails -> "Failed to open channel". */
	return (-EINVAL);
}

/* --- vmwgfx_msg.c: mksGuestStats ----------------------------------------- */

int
vmw_mksstat_reset_ioctl(struct drm_device *dev __unused, void *data __unused,
    struct drm_file *file_priv __unused)
{
	return (-ENODEV);
}

int
vmw_mksstat_add_ioctl(struct drm_device *dev __unused, void *data __unused,
    struct drm_file *file_priv __unused)
{
	return (-ENODEV);
}

int
vmw_mksstat_remove_ioctl(struct drm_device *dev __unused, void *data __unused,
    struct drm_file *file_priv __unused)
{
	return (-ENODEV);
}

int
vmw_mksstat_remove_all(struct vmw_private *dev_priv __unused)
{
	/* Called on unload; nothing was ever registered with the host. */
	return (0);
}
