/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-or-later
 */

/*
 * The DE2 bus of the Allwinner A64. Its mixers and clock unit are invisible to
 * simplebus because the node is not "simple-bus": SRAM C has to be handed to
 * the display engine before any register behind the bus is usable.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/module.h>

#include <dev/fdt/simplebus.h>
#include <dev/ofw/openfirm.h>
#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/ofw_bus_subr.h>
#include <dev/syscon/syscon.h>

#include "syscon_if.h"

/* System control register 1: who owns SRAM C. Clear means the display engine. */
#define	AW_SYSCON_SRAM_CTRL1	0x04
#define	AW_SRAM_C_TO_CPU	(1u << 24)

static int
aw_de2_bus_probe(device_t dev)
{

	if (!ofw_bus_status_okay(dev)) {
		return (ENXIO);
	}
	if (!ofw_bus_is_compatible(dev, "allwinner,sun50i-a64-de2")) {
		return (ENXIO);
	}
	device_set_desc(dev, "Allwinner A64 Display Engine 2.0 bus");
	return (BUS_PROBE_DEFAULT);
}

static int
aw_de2_bus_claim_sram(device_t dev)
{
	struct syscon *syscon;
	phandle_t section, controller;
	pcell_t sram[2];

	if (OF_getencprop(ofw_bus_get_node(dev), "allwinner,sram", sram,
	    sizeof(sram)) != sizeof(sram)) {
		device_printf(dev, "no allwinner,sram property\n");
		return (ENXIO);
	}
	/* sram-section -> mmio-sram -> system controller */
	section = OF_node_from_xref(sram[0]);
	controller = OF_parent(OF_parent(section));
	if (syscon_get_by_ofw_node(dev, controller, &syscon) != 0) {
		device_printf(dev, "cannot get the system controller\n");
		return (ENXIO);
	}
	return (SYSCON_MODIFY_4(syscon, AW_SYSCON_SRAM_CTRL1,
	    AW_SRAM_C_TO_CPU, 0));
}

static int
aw_de2_bus_attach(device_t dev)
{
	int error;

	error = aw_de2_bus_claim_sram(dev);
	if (error != 0) {
		return (error);
	}
	return (simplebus_attach(dev));
}

static device_method_t aw_de2_bus_methods[] = {
	DEVMETHOD(device_probe,		aw_de2_bus_probe),
	DEVMETHOD(device_attach,	aw_de2_bus_attach),
	DEVMETHOD_END
};

/* Named simplebus so that drivers registered on simplebus attach below it. */
DEFINE_CLASS_1(simplebus, aw_de2_bus_driver, aw_de2_bus_methods,
    sizeof(struct simplebus_softc), simplebus_driver);

DRIVER_MODULE(aw_de2_bus, simplebus, aw_de2_bus_driver, 0, 0);
