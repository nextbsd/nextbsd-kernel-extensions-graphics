# vmwgfx -- KMS driver for the VMware SVGA II / SVGA3 virtual GPU
# (PCI 15ad:0405, and 15ad:0406 on arm64). nextbsd/nextbsd#842, epic #841.
#
# Why it is here: VMSVGA is VirtualBox's DEFAULT display adapter for a new
# guest, and VMware's only one. vboxvideo binds 80ee:beef (VBoxVGA/VBoxSVGA)
# and nothing binds 15ad:0405, so on a default VirtualBox guest there is no
# /dev/dri/card0 and the Desktop does not start.
#
# Unlike bochs/vboxvideo/virtio-gpu this driver needs NONE of the helper
# modules (no simple-KMS, no VRAM GEM, no shmem GEM): it brings its own TTM
# placement managers and its own planes, and sits directly on drm.ko + ttm.ko.
# Its cost is the opposite of theirs -- the driver, not the helper layer.
#
# Source vendored from Linux v6.12.85, matching drm-kmod drm_v6.12.85_3.
# The uapi header <drm/vmwgfx_drm.h> is NOT vendored: drm-kmod already ships
# it and it is byte-identical to v6.12.85's.
#
# STATUS: non-gating build. Not on REQUIRED_KOS; wrapped as VMwareGraphics.kext
# when it links and its symbols resolve. The CI step
# runs `make -k` and prints what is still missing.
.include "../kconfig.mk"

SRCDIR=	${.CURDIR:H}/drivers/gpu/drm/vmwgfx

.PATH:	${SRCDIR} ${.CURDIR}

KMOD=	vmwgfx

EXPORT_SYMS=	YES

# Mirrors upstream drivers/gpu/drm/vmwgfx/Makefile (vmwgfx-y), in its order,
# minus one file, plus the FreeBSD glue.
#
# LEFT OUT:
#
#   vmwgfx_msg.c   The VMware "backdoor" RPC channel (host log, guestinfo
#                  query, the MSG ioctl) and mksGuestStats. On x86 it is built
#                  on <asm/vmware.h>'s vmware_hypercall1..7 and the
#                  high-bandwidth rep-in/out variants, which Linux selects at
#                  boot between IN/OUT, VMCALL and VMMCALL; LinuxKPI has none
#                  of that, nor <linux/objtool.h>, strncpy_from_user() or
#                  task_pgrp_vnr(). It is not needed for a picture: the driver
#                  itself calls vmw_disable_backdoor() whenever the hypervisor
#                  is not VMware, which is the VirtualBox case this work is
#                  for. vmwgfx_freebsd.c provides the eight entry points the
#                  rest of the driver calls, as "no backdoor" stubs. The file
#                  stays vendored so a later port has it to hand.
#
# KEPT, with FreeBSD deltas (all under #ifdef __FreeBSD__ in the file):
#
#   vmwgfx_page_dirty.c  Linux tracks dirty pages of a mapped buffer with
#                        mm/mapping_dirty_helpers.c (wp_shared_mapping_range,
#                        clean_record_shared_mapping_range) plus the
#                        page_mkwrite/pfn_mkwrite vm_ops. FreeBSD has neither.
#                        The file cannot be dropped -- surface and validation
#                        code call vmw_bo_dirty_*() -- so the FreeBSD build
#                        reports every page of a tracked buffer dirty on each
#                        scan. Correct, pessimistic, and only costs upload
#                        bandwidth.
#   vmwgfx_gem.c         debugfs is left in: LinuxKPI has debugfs and
#                        DEFINE_SHOW_ATTRIBUTE. Only the two mkwrite vm_ops
#                        members are compiled out.
#   vmwgfx_kms.c         ALL cursor code is kept (legacy FIFO cursor, cursor
#                        MOB, cursor bypass ioctl). The pointer working is a
#                        hard requirement of the epic.
SRCS=	\
	vmwgfx_execbuf.c \
	vmwgfx_gmr.c \
	vmwgfx_kms.c \
	vmwgfx_drv.c \
	vmwgfx_ioctl.c \
	vmwgfx_resource.c \
	vmwgfx_ttm_buffer.c \
	vmwgfx_cmd.c \
	vmwgfx_irq.c \
	vmwgfx_ldu.c \
	vmwgfx_overlay.c \
	vmwgfx_gmrid_manager.c \
	vmwgfx_fence.c \
	vmwgfx_bo.c \
	vmwgfx_scrn.c \
	vmwgfx_context.c \
	vmwgfx_surface.c \
	vmwgfx_prime.c \
	vmwgfx_mob.c \
	vmwgfx_shader.c \
	vmwgfx_cmdbuf_res.c \
	vmwgfx_cmdbuf.c \
	vmwgfx_stdu.c \
	vmwgfx_cotable.c \
	vmwgfx_so.c \
	vmwgfx_binding.c \
	vmwgfx_simple_resource.c \
	vmwgfx_va.c \
	vmwgfx_blit.c \
	vmwgfx_validation.c \
	vmwgfx_page_dirty.c \
	vmwgfx_streamoutput.c \
	vmwgfx_devcaps.c \
	ttm_object.c \
	vmwgfx_system_manager.c \
	vmwgfx_gem.c \
	vmwgfx_vkms.c \
	vmwgfx_freebsd.c

SRCS	+=			\
	opt_acpi.h		\
	opt_drm.h		\
	opt_platform.h		\
	opt_splash.h		\
	opt_syscons.h		\
	opt_teken.h		\
	acpi_if.h		\
	bus_if.h		\
	fb_if.h			\
	device_if.h		\
	pci_if.h		\
	vnode_if.h

CLEANFILES+= ${KMOD}.ko.full ${KMOD}.ko.debug

.include <bsd.kmod.mk>

# Included after <bsd.kmod.mk> because they expand variables it defines.
.include "../linuxkpi_version.mk"
.include "../compiler_flags.mk"

CFLAGS+= -I${.CURDIR:H}/linuxkpi/gplv2/include
CFLAGS+= -I${.CURDIR:H}/linuxkpi/bsd/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/common/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/dummy/include

# ../include and ../include/uapi come AFTER the linuxkpi paths on purpose, as
# in vboxvideo: the headers added for this driver (linux/rbtree_types.h,
# linux/hrtimer_types.h, linux/fsnotify.h, asm/page.h) exist because linuxkpi
# has no such file, so they can only ever be found, never shadow one.
CFLAGS+= -I${.CURDIR:H}/include
CFLAGS+= -I${.CURDIR:H}/include/drm
CFLAGS+= -I${.CURDIR:H}/include/uapi
# drivers/gpu for <drm/drm_os_freebsd.h>; SRCDIR for the driver's own headers
# and its "device_include/..." includes; .CURDIR for vmwgfx_freebsd.h, which
# vmwgfx_drv.h pulls in under #ifdef __FreeBSD__.
CFLAGS+= -I${.CURDIR:H}/drivers/gpu -I${SRCDIR} -I${.CURDIR}

CFLAGS+= '-DKBUILD_MODNAME="${KMOD}"'
CFLAGS+= '-DLINUXKPI_PARAM_PREFIX=vmwgfx_' -DDRM_SYSCTL_PARAM_PREFIX=_${KMOD}
CFLAGS+= ${KCONFIG:C/(.*)/-DCONFIG_\1/}
# CONFIG_DRM_VMWGFX_MKSSTATS stays undefined: it is x86-only instrumentation
# that lives in the excluded vmwgfx_msg.c and reads the TSC around every ioctl.

# The same set every drm-kmod driver applies to vendored Linux sources.
CWARNFLAGS += -Wno-pointer-arith -Wno-format -Wno-cast-qual

# The CI probe step passes VMWGFX_PROBE=1: lift clang's 20-errors-per-file cap
# so one run reports every gap in a file instead of the first screenful.
.if defined(VMWGFX_PROBE)
CFLAGS+= -ferror-limit=0
.endif
