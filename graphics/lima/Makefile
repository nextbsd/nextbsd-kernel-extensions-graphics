# lima -- the ARM Mali-400/450 (Utgard) GPU driver, first for the Allwinner A64.
#
# A render-only DRM device, like v3d: the display is another driver
# (sun4i_kms on the A64) and Mesa's kmsro joins the two.
#
# Vendored UNMODIFIED from Linux v6.12.85, the version drm-kmod
# drm_v6.12.85_3 follows. Files and licenses: README.md.
#
# Not vendored: lima_devfreq.c. LinuxKPI has no devfreq, OPP or cooling
# framework; lima_devfreq_none.c takes upstream's "no devfreq" path.
#
# The GPU scheduler comes from drm.ko and the shmem GEM helpers from
# drm_shmem_helpers.ko, as for v3d.
#
.include "../kconfig.mk"

SRCDIR=	${.CURDIR:H}/drivers/gpu/drm/lima

.PATH:	${SRCDIR} ${.CURDIR} ${.CURDIR:H}/lkpi

KMOD=	lima

# No EXPORT_SYMS: nothing links against this module.

SRCS=	\
	lima_bcast.c \
	lima_ctx.c \
	lima_device.c \
	lima_dlbu.c \
	lima_drv.c \
	lima_gem.c \
	lima_gp.c \
	lima_l2_cache.c \
	lima_mmu.c \
	lima_pmu.c \
	lima_pp.c \
	lima_sched.c \
	lima_trace.c \
	lima_vm.c

SRCS+=	\
	lima_devfreq_none.c \
	lima_lkpi.c \
	lima_newbus.c \
	lima_prime.c \
	lkpi_of.c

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
	ofw_bus_if.h		\
	vnode_if.h		\
	clknode_if.h		\
	regnode_if.h		\
	iicbus_if.h

CLEANFILES+= ${KMOD}.ko.full ${KMOD}.ko.debug

.include <bsd.kmod.mk>

.include "../linuxkpi_version.mk"
.include "../compiler_flags.mk"

# The private LinuxKPI has to stay first; see vc4_kms/Makefile.
CFLAGS+= -I${.CURDIR:H}/lkpi -DLKPI_PFX=${KMOD}_

CFLAGS+= -I${.CURDIR:H}/linuxkpi/gplv2/include
CFLAGS+= -I${.CURDIR:H}/linuxkpi/bsd/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/common/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/dummy/include

CFLAGS+= -I${.CURDIR:H}/include
CFLAGS+= -I${.CURDIR:H}/include/drm
CFLAGS+= -I${.CURDIR:H}/include/uapi
CFLAGS+= -I${.CURDIR:H}/drivers/gpu -I${SRCDIR}
# <linux/devfreq.h>
CFLAGS+= -I${.CURDIR}

CFLAGS+= '-DKBUILD_MODNAME="${KMOD}"'
CFLAGS+= '-DLINUXKPI_PARAM_PREFIX=lima_' -DDRM_SYSCTL_PARAM_PREFIX=_${KMOD}

CFLAGS+= ${KCONFIG:NDEBUG_FS:C/(.*)/-DCONFIG_\1/}
CFLAGS+= -DCONFIG_MMU=1

CFLAGS+= -include ${.CURDIR:H}/lkpi/lkpi_drm.h
CFLAGS+= -include ${.CURDIR}/lima_compat.h

# FreeBSD's struct resource instead of LinuxKPI's; see lkpi_drm.h.
CFLAGS.lkpi_of.c+=	-DLKPI_NO_IOPORT -DLIMA_COMPAT_IMPL
CFLAGS.lima_lkpi.c+=	-DLKPI_NO_IOPORT -DLIMA_COMPAT_IMPL
CFLAGS.lima_newbus.c+=	-DLKPI_NO_IOPORT -DLIMA_COMPAT_IMPL
# Calls the shared helper that lima_compat.h renames for the driver.
CFLAGS.lima_prime.c+=	-DLIMA_COMPAT_IMPL

CFLAGS+= -ferror-limit=0

CWARNFLAGS += -Wno-pointer-arith -Wno-format -Wno-cast-qual
CWARNFLAGS += -Wno-void-pointer-to-enum-cast
