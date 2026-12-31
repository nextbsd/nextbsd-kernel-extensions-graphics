/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-or-later
 */

/*
 * newbus attachment of the vendored sun4i platform drivers. LinuxKPI has no
 * platform bus, so each block gets a newbus driver that calls the vendored
 * probe (see ../lkpi/lkpi_newbus.h). The master finds its components through
 * the device-tree graph below "allwinner,pipelines" and binds once the last
 * one has called component_add().
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/sysctl.h>

#include <dev/clk/clk.h>
#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/ofw_bus_subr.h>

#include <linux/platform_device.h>

#include "lkpi_newbus.h"

/* In linux_i2c.c, which has no header for it. */
extern driver_t lkpi_iic_driver;

SYSCTL_NODE(_hw, OID_AUTO, sun4i_kms, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "Allwinner display engine KMS");

/* The rate the TV pixel clocks 148.5, 74.25 and 27 MHz are fractions of. */
#define	AW_PLL_VIDEO0_HZ	297000000

extern struct platform_driver sun4i_drv_platform_driver;
extern struct platform_driver sun8i_mixer_platform_driver;
extern struct platform_driver sun4i_tcon_platform_driver;
extern struct platform_driver sun8i_hdmi_phy_driver;
extern struct platform_driver sun8i_dw_hdmi_pltfm_driver;

/*
 * Once bound, the blocks hold pointers into each other, into the DRM device
 * and into interrupt handlers LinuxKPI does not release on detach, and there
 * is no firmware framebuffer to go back to. The module stays until reboot.
 */
static int
sun4i_newbus_stay(device_t dev __unused)
{

	return (EBUSY);
}

/*
 * AwHDMIAudio.kext can own the HDMI node, when it was told to provide sound on
 * the firmware's picture. The display engine would then wait for its HDMI half
 * for good and nobody would say why.
 */
static bool
sun4i_hdmi_is_taken(device_t dev)
{
	device_t *pcms;
	int i, n;
	bool taken;

	if (devclass_get_devices(devclass_find("pcm"), &pcms, &n) != 0) {
		return (false);
	}
	taken = false;
	for (i = 0; i < n; i++) {
		if (device_is_attached(pcms[i]) &&
		    ofw_bus_is_compatible(pcms[i],
		    "allwinner,sun50i-a64-dw-hdmi")) {
			device_printf(dev, "%s holds the HDMI transmitter: boot "
			    "without hw.aw_hdmi_audio.standalone to use the "
			    "display driver\n", device_get_nameunit(pcms[i]));
			taken = true;
		}
	}
	free(pcms, M_TEMP);
	return (taken);
}

/* What follows the named arguments are further methods, commas included. */
#define	SUN4I_DRIVER(ident, linux_driver, desc, attach, ...)		\
static int								\
ident##_newbus_probe(device_t dev)					\
{									\
									\
	return (lkpi_newbus_probe(dev, &linux_driver, desc));		\
}									\
									\
static device_method_t ident##_newbus_methods[] = {			\
	DEVMETHOD(device_probe,		ident##_newbus_probe),		\
	DEVMETHOD(device_attach,	attach),			\
	/* Asked of all modules before the first one is unloaded. */	\
	DEVMETHOD(device_quiesce,	sun4i_newbus_stay),		\
	DEVMETHOD(device_detach,	sun4i_newbus_stay),		\
	__VA_ARGS__							\
	DEVMETHOD_END							\
};									\
									\
static driver_t ident##_newbus_driver = {				\
	#ident,								\
	ident##_newbus_methods,						\
	sizeof(struct lkpi_newbus_softc),				\
}

#define	SUN4I_DEVICE(ident, linux_driver, desc, ...)			\
static int								\
ident##_newbus_attach(device_t dev)					\
{									\
									\
	return (lkpi_newbus_attach(dev, &linux_driver, #ident));	\
}									\
									\
SUN4I_DRIVER(ident, linux_driver, desc, ident##_newbus_attach,	\
    __VA_ARGS__)

/*
 * Every clock of the HDMI pipeline divides the PLL the PHY names. It is set
 * here because this driver attaches first: once the TCON or the HDMI
 * controller runs from it, the clock framework refuses to change it.
 */
static int
sun8i_hdmi_phy_newbus_attach(device_t dev)
{
	clk_t pll;
	uint64_t freq;
	int error;

	if (sun4i_hdmi_is_taken(dev)) {
		return (EBUSY);
	}
	error = clk_get_by_ofw_name(dev, 0, "pll-0", &pll);
	if (error != 0) {
		device_printf(dev, "cannot get the video PLL: %d\n", error);
		return (ENXIO);
	}
	/*
	 * U-Boot's picture usually runs from this very rate. The framework
	 * only knows that once somebody has asked for it; otherwise it writes
	 * the PLL again, which loses lock and takes the picture with it.
	 */
	error = clk_get_freq(pll, &freq);
	if (error == 0 && freq != AW_PLL_VIDEO0_HZ) {
		error = clk_set_freq(pll, AW_PLL_VIDEO0_HZ, 0);
	}
	clk_release(pll);
	if (error != 0) {
		device_printf(dev, "cannot set the video PLL to %d Hz: %d\n",
		    AW_PLL_VIDEO0_HZ, error);
		return (ENXIO);
	}
	return (lkpi_newbus_attach(dev, &sun8i_hdmi_phy_driver,
	    "sun8i_hdmi_phy"));
}

SUN4I_DRIVER(sun8i_hdmi_phy, sun8i_hdmi_phy_driver, "Allwinner HDMI PHY",
    sun8i_hdmi_phy_newbus_attach);
SUN4I_DEVICE(sun8i_mixer, sun8i_mixer_platform_driver, "Allwinner DE2 mixer");
SUN4I_DEVICE(sun4i_tcon, sun4i_tcon_platform_driver, "Allwinner TCON");

/*
 * The sound child (sun8i_hdmi_snd.c) answers for the HDMI node, as this device
 * has a driver already: the kernel then finds the kext that claims the node
 * for the child and has it loaded. Only that child: as the parent of a node,
 * the DDC bus would look for I2C devices in it.
 */
static const struct ofw_bus_devinfo *
sun8i_dw_hdmi_get_devinfo(device_t dev, device_t child)
{

	if (device_get_name(child) == NULL ||
	    strcmp(device_get_name(child), "pcm") != 0) {
		return (NULL);
	}
	return (OFW_BUS_GET_DEVINFO(device_get_parent(dev), dev));
}

#define	SUN8I_DW_HDMI_METHODS						\
	DEVMETHOD(ofw_bus_get_devinfo,	sun8i_dw_hdmi_get_devinfo),	\
	DEVMETHOD(ofw_bus_get_compat,	ofw_bus_gen_get_compat),	\
	DEVMETHOD(ofw_bus_get_model,	ofw_bus_gen_get_model),		\
	DEVMETHOD(ofw_bus_get_name,	ofw_bus_gen_get_name),		\
	DEVMETHOD(ofw_bus_get_node,	ofw_bus_gen_get_node),		\
	DEVMETHOD(ofw_bus_get_type,	ofw_bus_gen_get_type),

SUN4I_DEVICE(sun8i_dw_hdmi, sun8i_dw_hdmi_pltfm_driver,
    "DesignWare HDMI transmitter", SUN8I_DW_HDMI_METHODS);

static int
sun4i_drm_newbus_attach(device_t dev)
{

	if (sun4i_hdmi_is_taken(dev)) {
		return (EBUSY);
	}
	return (lkpi_newbus_attach(dev, &sun4i_drv_platform_driver,
	    "sun4i_drm"));
}

SUN4I_DRIVER(sun4i_drm, sun4i_drv_platform_driver,
    "Allwinner display engine (KMS)", sun4i_drm_newbus_attach);

/*
 * The PHY is not a component: the HDMI driver looks it up when it binds and
 * there is no deferred probe to retry. An earlier pass and the first place
 * among the modules put it before the others in both cases, at boot and when
 * the kext is loaded later.
 */
EARLY_DRIVER_MODULE_ORDERED(sun8i_hdmi_phy, simplebus,
    sun8i_hdmi_phy_newbus_driver, 0, 0, SI_ORDER_FIRST, BUS_PASS_SUPPORTDEV);
/* The mixers sit below aw_de2_bus, which is a simplebus by name. */
DRIVER_MODULE(sun8i_mixer, simplebus, sun8i_mixer_newbus_driver, 0, 0);
DRIVER_MODULE(sun4i_tcon, simplebus, sun4i_tcon_newbus_driver, 0, 0);
DRIVER_MODULE(sun8i_dw_hdmi, simplebus, sun8i_dw_hdmi_newbus_driver, 0, 0);
/* The display-engine node is a child of the root: ofwbus. */
DRIVER_MODULE_ORDERED(sun4i_drm, ofwbus, sun4i_drm_newbus_driver, 0, 0,
    SI_ORDER_ANY);
/*
 * The HDMI controller's own DDC bus. LinuxKPI puts each i2c_adapter on a
 * lkpi_iic child of its device, and registers that driver for the DRM core's
 * devices only.
 */
DRIVER_MODULE(lkpi_iic, sun8i_dw_hdmi, lkpi_iic_driver, 0, 0);
MODULE_VERSION(sun4i_kms, 1);

/* MODULE_DEPEND is depth 1, see ../vc4_kms/vc4_master_newbus.c. */
MODULE_DEPEND(sun4i_kms, drmn, 2, 2, 2);
MODULE_DEPEND(sun4i_kms, dmabuf, 1, 1, 1);
MODULE_DEPEND(sun4i_kms, drm_dma_helpers, 1, 1, 1);
MODULE_DEPEND(sun4i_kms, drm_extra_helpers, 1, 1, 1);
MODULE_DEPEND(sun4i_kms, linuxkpi, 1, 1, 1);
MODULE_DEPEND(sun4i_kms, linuxkpi_video, 1, 1, 1);
MODULE_DEPEND(sun4i_kms, iicbus, 1, 1, 1);
