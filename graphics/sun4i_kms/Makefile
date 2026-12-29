# sun4i_kms -- Allwinner A64 display engine (DE2 mixers, TCON, DesignWare HDMI).
# HDMI only. The files under drivers/gpu/drm/ are from Linux v6.12.85, the
# version of the drm-kmod tag, see README.md.

.include "../kconfig.mk"

SRCDIR=	${.CURDIR:H}/drivers/gpu/drm/sun4i
DWDIR=	${.CURDIR:H}/drivers/gpu/drm/bridge/synopsys

.PATH:	${SRCDIR} ${DWDIR} ${.CURDIR:H}/drivers/gpu/drm ${.CURDIR} ${.CURDIR:H}/lkpi

KMOD=	sun4i_kms

EXPORT_SYMS=	YES

# Vendored.
SRCS=	\
	sun4i_drv.c \
	sun4i_framebuffer.c \
	sun4i_crtc.c \
	sun4i_tcon.c \
	sun4i_tcon_dclk.c \
	sun4i_rgb.c \
	sun4i_lvds.c \
	sun8i_mixer.c \
	sun8i_ui_layer.c \
	sun8i_vi_layer.c \
	sun8i_ui_scaler.c \
	sun8i_vi_scaler.c \
	sun8i_csc.c \
	sun8i_dw_hdmi.c \
	sun8i_hdmi_phy.c \
	sun8i_hdmi_phy_clk.c \
	dw-hdmi.c \
	dw-hdmi-i2s-audio.c \
	drm_of.c

# The module-private LinuxKPI.
SRCS+=	\
	lkpi_component.c \
	lkpi_of.c \
	lkpi_drm.c \
	lkpi_platform.c \
	lkpi_irq.c \
	lkpi_newbus.c \
	lkpi_of_graph.c \
	lkpi_regmap.c \
	lkpi_regulator.c \
	lkpi_clk_provider.c

# Ours.
SRCS+=	\
	sun4i_kms_newbus.c \
	sun8i_hdmi_snd.c \
	aw_de2_bus.c
AW_BSD_SRCS=	aw_de2_bus.c

SRCS+=	\
	opt_acpi.h \
	opt_drm.h \
	opt_platform.h \
	opt_splash.h \
	opt_syscons.h \
	opt_teken.h \
	bus_if.h \
	device_if.h \
	fb_if.h \
	ofw_bus_if.h \
	vnode_if.h \
	clknode_if.h \
	hwreset_if.h \
	iicbus_if.h \
	regdev_if.h \
	regnode_if.h \
	syscon_if.h \
	pci_if.h

CLEANFILES+= ${KMOD}.ko.full ${KMOD}.ko.debug

.include <bsd.kmod.mk>

.include "../linuxkpi_version.mk"
.include "../compiler_flags.mk"

# The module-private LinuxKPI must stay first on the include path, see
# ../vc4_kms/Makefile.
CFLAGS+= -I${.CURDIR:H}/lkpi -DLKPI_PFX=${KMOD}_
# The driver implements the TCON data clock and the PHY clock itself, see
# ../lkpi/linux/clk-provider.h.
CFLAGS+= -DLKPI_CLK_PROVIDER
CFLAGS+= -I${.CURDIR:H}/linuxkpi/gplv2/include
CFLAGS+= -I${.CURDIR:H}/linuxkpi/bsd/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/common/include
CFLAGS+= -I${SYSDIR}/compat/linuxkpi/dummy/include
CFLAGS+= -I${.CURDIR:H}/include
CFLAGS+= -I${.CURDIR:H}/include/drm
CFLAGS+= -I${.CURDIR:H}/include/uapi
CFLAGS+= -I${.CURDIR:H}/drivers/gpu -I${SRCDIR} -I${DWDIR}
CFLAGS+= -I${.CURDIR}

CFLAGS+= '-DKBUILD_MODNAME="${KMOD}"'
CFLAGS+= '-DLINUXKPI_PARAM_PREFIX=sun4i_kms_' -DDRM_SYSCTL_PARAM_PREFIX=_${KMOD}
CFLAGS+= ${KCONFIG:NDEBUG_FS:C/(.*)/-DCONFIG_\1/}
CFLAGS+= -DCONFIG_MMU=1

LKPI_FORCE_INCLUDES+= -include ${.CURDIR:H}/lkpi/lkpi_drm.h
CFLAGS+= ${"${AW_BSD_SRCS:M${.IMPSRC:T}}" == "":?${LKPI_FORCE_INCLUDES}:}

# newbus and LinuxKPI both define struct resource.
CFLAGS.lkpi_of.c+=		-DLKPI_NO_IOPORT
CFLAGS.lkpi_platform.c+=	-DLKPI_NO_IOPORT
CFLAGS.lkpi_irq.c+=		-DLKPI_NO_IOPORT
CFLAGS.lkpi_newbus.c+=		-DLKPI_NO_IOPORT
CFLAGS.lkpi_of_graph.c+=	-DLKPI_NO_IOPORT
CFLAGS.lkpi_regulator.c+=	-DLKPI_NO_IOPORT
CFLAGS.sun4i_kms_newbus.c+=	-DLKPI_NO_IOPORT
CFLAGS.sun8i_hdmi_snd.c+=	-DLKPI_NO_IOPORT

CWARNFLAGS += -Wno-pointer-arith -Wno-format -Wno-cast-qual
CWARNFLAGS += -Wno-void-pointer-to-enum-cast
