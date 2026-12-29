/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * newbus attachment for the vendored lima driver (ARM Mali-400/450).
 *
 * lima is a Linux platform driver and LinuxKPI has no platform bus, so this
 * attaches to the device-tree node and calls the vendored probe, the way
 * v3d_newbus.c does. lima is a single device that registers its render node
 * from probe; there is no component to wait for.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/rman.h>
#include <sys/sysctl.h>

#include <vm/vm.h>
#include <vm/vm_param.h>
#include <vm/vm_page.h>
#include <vm/vm_phys.h>

#include <dev/clk/clk.h>
#include <dev/ofw/openfirm.h>
#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/ofw_bus_subr.h>

#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/of.h>
#include <linux/platform_device.h>

/* clk(9)'s, not the Linux one of <linux/clk.h>. */
#undef clk_get_parent

/* module_param() in lima_drv.c hangs its tunables below this. */
SYSCTL_NODE(_hw, OID_AUTO, lima, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "ARM Mali-400/450 GPU");

struct lima_newbus_softc {
	struct platform_device	pdev;
	struct device_node	node;
};

/*
 * The rate of the only entry in the node's operating-points-v2 table, or 0
 * when there is no table or a choice to make. Choosing between entries is
 * devfreq's job (voltage, temperature), which is not here, so such a part
 * keeps the rate the firmware left.
 */
static uint64_t
lima_single_opp(phandle_t node)
{
	phandle_t table, opp;
	pcell_t xref, hz[2];
	uint64_t rate = 0;
	int n = 0;

	if (OF_getencprop(node, "operating-points-v2", &xref,
	    sizeof(xref)) != sizeof(xref)) {
		return (0);
	}
	table = OF_node_from_xref(xref);
	for (opp = OF_child(table); opp != 0; opp = OF_peer(opp)) {
		if (OF_getencprop(opp, "opp-hz", hz, sizeof(hz)) !=
		    sizeof(hz)) {
			continue;
		}
		rate = ((uint64_t)hz[0] << 32) | hz[1];
		n++;
	}
	return (n == 1 ? rate : 0);
}

/*
 * Linux leaves the core clock to devfreq, which moves it to the table's rate.
 * Done before the probe, while the clock is still gated.
 */
static int
lima_set_core_rate(device_t dev, phandle_t node)
{
	clk_t clk, pll;
	uint64_t want, rate;
	int error;

	want = lima_single_opp(node);
	if (want == 0) {
		return (0);
	}

	error = clk_get_by_ofw_name(dev, node, "core", &clk);
	if (error != 0) {
		device_printf(dev, "no core clock: %d\n", error);
		return (error);
	}

	/*
	 * The A64's PLL_GPU feeds nothing but the GPU, and the clock driver
	 * does not pass a rate change on to it. Not done for other parts,
	 * where the parent may be shared.
	 */
	if (ofw_bus_is_compatible(dev, "allwinner,sun50i-a64-mali")) {
		error = clk_get_parent(clk, &pll);
		if (error == 0) {
			error = clk_set_freq(pll, want, 0);
			(void)clk_release(pll);
		}
	}
	if (error == 0) {
		error = clk_set_freq(clk, want, CLK_SET_ROUND_DOWN);
	}
	if (error == 0) {
		error = clk_get_freq(clk, &rate);
	}
	(void)clk_release(clk);
	if (error != 0) {
		device_printf(dev, "cannot set the core clock to %ju Hz: %d\n",
		    (uintmax_t)want, error);
		return (error);
	}
	device_printf(dev, "core clock %ju Hz\n", (uintmax_t)rate);
	return (0);
}

static int
lima_newbus_probe(device_t dev)
{
	const struct of_device_id *id;

	if (!ofw_bus_status_okay(dev)) {
		return (ENXIO);
	}
	for (id = lima_get_platform_driver()->driver.of_match_table;
	    id->compatible[0] != '\0'; id++) {
		if (ofw_bus_is_compatible(dev, id->compatible)) {
			device_set_desc(dev, "ARM Mali-400/450 GPU");
			return (BUS_PROBE_DEFAULT);
		}
	}
	return (ENXIO);
}

static void
lima_newbus_release(struct lima_newbus_softc *sc)
{

	/* Everything lima_lkpi.c handed out, newest first. */
	lkpi_devres_release_free_list(&sc->pdev.dev);
	lkpi_clear_of_node(&sc->pdev.dev);
	linux_dma_priv_uninit(&sc->pdev.dev);
	mtx_destroy(&sc->pdev.dev.devres_lock);
	kfree(sc->pdev.dev.kobj.name);
	sc->pdev.dev.kobj.name = NULL;
}

static int
lima_newbus_attach(device_t dev)
{
	struct lima_newbus_softc *sc = device_get_softc(dev);
	struct platform_driver *drv = lima_get_platform_driver();
	phandle_t node = ofw_bus_get_node(dev);
	int error;

	/*
	 * The GPU addresses 32 bits. Linux asks for its pages below 4 GB;
	 * LinuxKPI cannot, and busdma would silently substitute bounce pages
	 * that the CPU's mapping never sees. No A64 board has memory there.
	 */
	if (vm_phys_segs[vm_phys_nsegs - 1].end >
	    (vm_paddr_t)BUS_SPACE_MAXADDR_32BIT + 1) {
		device_printf(dev, "memory above 4 GB is not supported\n");
		return (ENXIO);
	}

	error = lima_set_core_rate(dev, node);
	if (error != 0) {
		return (error);
	}

	sc->node.node = (intptr_t)node;
	sc->pdev.name = "lima";
	sc->pdev.dev.bsddev = dev;
	/* Every interrupt is asked for by name. */
	sc->pdev.dev.irq = LINUX_IRQ_INVALID;
	INIT_LIST_HEAD(&sc->pdev.dev.devres_head);
	spin_lock_init(&sc->pdev.dev.devres_lock);
	/* Held for good: newbus frees the softc, so a last put must not. */
	kref_init(&sc->pdev.dev.kobj.kref);
	INIT_LIST_HEAD(&sc->pdev.dev.irqents);
	dev_set_name(&sc->pdev.dev, "lima.%d", device_get_unit(dev));
	lkpi_set_of_node(&sc->pdev.dev, &sc->node, drv->driver.of_match_table);

	/* Without this every DMA allocation in LinuxKPI fails. */
	error = -linux_dma_priv_init(&sc->pdev.dev, DMA_BIT_MASK(32),
	    DMA_BIT_MASK(32));
	if (error == 0) {
		error = -drv->probe(&sc->pdev);
	}
	if (error != 0) {
		device_printf(dev, "lima probe failed: %d\n", error);
		lima_newbus_release(sc);
		return (ENXIO);
	}
	return (0);
}

static int
lima_newbus_detach(device_t dev)
{
	struct lima_newbus_softc *sc = device_get_softc(dev);

	lima_get_platform_driver()->remove_new(&sc->pdev);
	lima_newbus_release(sc);
	return (0);
}

static device_method_t lima_newbus_methods[] = {
	DEVMETHOD(device_probe,		lima_newbus_probe),
	DEVMETHOD(device_attach,	lima_newbus_attach),
	DEVMETHOD(device_detach,	lima_newbus_detach),
	DEVMETHOD_END
};

static driver_t lima_newbus_driver = {
	"lima",
	lima_newbus_methods,
	sizeof(struct lima_newbus_softc),
};

/* SUPPORTDEV: after the clock and reset providers it takes at attach. */
EARLY_DRIVER_MODULE(lima, simplebus, lima_newbus_driver, 0, 0,
    BUS_PASS_SUPPORTDEV);
EARLY_DRIVER_MODULE(lima_ofwbus, ofwbus, lima_newbus_driver, 0, 0,
    BUS_PASS_SUPPORTDEV);

/*
 * The linker searches only a module's own dependencies: the DRM core with the
 * GPU scheduler, the shmem GEM helpers, and dma_fence.
 */
MODULE_DEPEND(lima, drmn, 2, 2, 2);
MODULE_DEPEND(lima, drm_shmem_helpers, 1, 1, 1);
MODULE_DEPEND(lima, dmabuf, 1, 1, 1);
MODULE_DEPEND(lima, linuxkpi, 1, 1, 1);
MODULE_VERSION(lima, 1);
