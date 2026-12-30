/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * The bus-facing half of lima_compat.h: interrupts, registers, clocks, resets
 * and the supply on FreeBSD's own frameworks, each released through LinuxKPI's
 * devres list when lima_newbus.c detaches.
 *
 * "struct resource" here is FreeBSD's (sys/rman.h), hence -DLKPI_NO_IOPORT in
 * the Makefile. Error codes returned to lima are negative.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mutex.h>
#include <sys/proc.h>
#include <sys/queue.h>
#include <sys/rman.h>

#include <machine/atomic.h>
#include <machine/bus.h>
#include <machine/resource.h>

#include <dev/clk/clk.h>
#include <dev/hwreset/hwreset.h>
#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/openfirm.h>
#include <dev/regulator/regulator.h>

static MALLOC_DEFINE(M_LIMA, "lima", "lima GPU driver glue");

/* Interrupts */

struct lima_irq {
	TAILQ_ENTRY(lima_irq)	 link;
	device_t		 dev;
	unsigned int		 irq;
	int			 rid;
	struct resource		*res;
	void			*cookie;
	irq_handler_t		 handler;
	void			*arg;
	volatile u_int		 busy;
};

static TAILQ_HEAD(, lima_irq) lima_irqs = TAILQ_HEAD_INITIALIZER(lima_irqs);
static struct mtx lima_irq_mtx;
MTX_SYSINIT(lima_irq_mtx, &lima_irq_mtx, "lima irqs", MTX_DEF);

/*
 * The handlers take spinlocks, and a LinuxKPI spinlock may sleep, so they
 * cannot run here. The filter exists to mark the interrupt as taken from the
 * moment the CPU has it, which is what synchronize_irq() promises to wait for.
 */
static int
lima_irq_filter(void *p)
{
	struct lima_irq *e = p;

	atomic_store_rel_int(&e->busy, 1);
	return (FILTER_SCHEDULE_THREAD);
}

static void
lima_irq_thread(void *p)
{
	struct lima_irq *e = p;

	(void)e->handler((int)e->irq, e->arg);
	atomic_store_rel_int(&e->busy, 0);
}

int
lima_request_irq(struct device *dev, unsigned int irq, irq_handler_t handler,
    const char *name, void *arg)
{
	struct lima_irq *e;
	int error;

	if (!LKPI_IRQ_IS_OF(irq)) {
		return (-EINVAL);
	}

	e = malloc(sizeof(*e), M_LIMA, M_WAITOK | M_ZERO);
	e->dev = dev->bsddev;
	e->irq = irq;
	e->rid = LKPI_IRQ_OF_RID(irq);
	e->handler = handler;
	e->arg = arg;
	e->res = bus_alloc_resource_any(e->dev, SYS_RES_IRQ, &e->rid,
	    RF_ACTIVE | RF_SHAREABLE);
	if (e->res == NULL) {
		free(e, M_LIMA);
		return (-ENXIO);
	}
	error = bus_setup_intr(e->dev, e->res, INTR_TYPE_MISC | INTR_MPSAFE,
	    lima_irq_filter, lima_irq_thread, e, &e->cookie);
	if (error != 0) {
		bus_release_resource(e->dev, SYS_RES_IRQ, e->rid, e->res);
		free(e, M_LIMA);
		return (-error);
	}
	(void)bus_describe_intr(e->dev, e->res, e->cookie, "%s", name);

	mtx_lock(&lima_irq_mtx);
	TAILQ_INSERT_TAIL(&lima_irqs, e, link);
	mtx_unlock(&lima_irq_mtx);
	return (0);
}

void
lima_free_irq(struct device *dev, unsigned int irq, void *arg)
{
	struct lima_irq *e;

	mtx_lock(&lima_irq_mtx);
	TAILQ_FOREACH(e, &lima_irqs, link) {
		if (e->dev == dev->bsddev && e->irq == irq && e->arg == arg) {
			TAILQ_REMOVE(&lima_irqs, e, link);
			break;
		}
	}
	mtx_unlock(&lima_irq_mtx);
	if (e == NULL) {
		device_printf(dev->bsddev, "freeing unknown interrupt %#x\n",
		    irq);
		return;
	}

	/* Waits for a running handler. */
	bus_teardown_intr(e->dev, e->res, e->cookie);
	bus_release_resource(e->dev, SYS_RES_IRQ, e->rid, e->res);
	free(e, M_LIMA);
}

/*
 * LinuxKPI's synchronize_irq() looks the number up among the kernel's
 * interrupts, does not find a device-tree tag and returns at once. The job
 * timeout handler relies on the wait to tell a late interrupt from a hung GPU.
 */
void
lima_synchronize_irq(unsigned int irq)
{
	struct lima_irq *e;

	mtx_lock(&lima_irq_mtx);
	TAILQ_FOREACH(e, &lima_irqs, link) {
		if (e->irq == irq) {
			break;
		}
	}
	mtx_unlock(&lima_irq_mtx);

	/* Entries go away only in detach, after the scheduler has stopped. */
	while (e != NULL && atomic_load_acq_int(&e->busy) != 0) {
		pause("limairq", 1);
	}
}

/* Registers */

struct lima_mem {
	device_t	 dev;
	int		 rid;
	struct resource	*res;
};

static void
lima_mem_release(void *p)
{
	struct lima_mem *m = p;

	bus_release_resource(m->dev, SYS_RES_MEMORY, m->rid, m->res);
	free(m, M_LIMA);
}

void *
lima_ioremap_resource(struct platform_device *pdev, unsigned int index)
{
	struct lima_mem *m;
	void *va;
	int error;

	m = malloc(sizeof(*m), M_LIMA, M_WAITOK | M_ZERO);
	m->dev = pdev->dev.bsddev;
	m->rid = (int)index;
	m->res = bus_alloc_resource_any(m->dev, SYS_RES_MEMORY, &m->rid,
	    RF_ACTIVE);
	if (m->res == NULL) {
		free(m, M_LIMA);
		return (ERR_PTR(-ENOMEM));
	}
	va = rman_get_virtual(m->res);
	error = devm_add_action_or_reset(&pdev->dev, lima_mem_release, m);
	if (error != 0) {
		return (ERR_PTR(error));
	}
	return (va);
}

/* Clocks */

static void
lima_clk_release(void *p)
{

	(void)clk_release((clk_t)p);
}

struct clk *
lima_clk_get(struct device *dev, const char *id)
{
	clk_t clk;
	int error;

	error = clk_get_by_ofw_name(dev->bsddev, 0, id, &clk);
	if (error != 0) {
		return (ERR_PTR(-error));
	}
	error = devm_add_action_or_reset(dev, lima_clk_release, clk);
	if (error != 0) {
		return (ERR_PTR(error));
	}
	return ((struct clk *)clk);
}

/* Resets */

static void
lima_reset_release(void *p)
{

	hwreset_array_release((hwreset_array_t)p);
}

/*
 * NULL, "this part has no reset", is for a node without the property. A reset
 * that is described but cannot be had is an error: the GPU would stay in it.
 */
struct reset_control *
lima_reset_get(struct device *dev)
{
	hwreset_array_t rsts;
	phandle_t node;
	int error;

	node = ofw_bus_get_node(dev->bsddev);
	if (!OF_hasprop(node, "resets")) {
		return (NULL);
	}
	error = hwreset_array_get_ofw(dev->bsddev, node, &rsts);
	if (error != 0) {
		return (ERR_PTR(-error));
	}
	error = devm_add_action_or_reset(dev, lima_reset_release, rsts);
	if (error != 0) {
		return (ERR_PTR(error));
	}
	return ((struct reset_control *)rsts);
}

int
lima_reset_assert(struct reset_control *rstc)
{

	return (-hwreset_array_assert((hwreset_array_t)rstc));
}

int
lima_reset_deassert(struct reset_control *rstc)
{

	return (-hwreset_array_deassert((hwreset_array_t)rstc));
}

/* Supply */

static void
lima_supply_release(void *p)
{

	(void)regulator_release((regulator_t)p);
}

/*
 * lima takes -ENODEV as "no supply described" and carries on. That is the
 * normal case on the A64, whose GPU hangs on VDD-SYS and has no mali-supply.
 * A supply that is described but missing must not look the same.
 */
struct regulator *
lima_supply_get(struct device *dev, const char *id)
{
	char prop[32];
	regulator_t reg;
	phandle_t node;
	int error;

	node = ofw_bus_get_node(dev->bsddev);
	snprintf(prop, sizeof(prop), "%s-supply", id);
	if (!OF_hasprop(node, prop)) {
		return (ERR_PTR(-ENODEV));
	}
	error = regulator_get_by_ofw_property(dev->bsddev, node, prop, &reg);
	if (error != 0) {
		return (ERR_PTR(error == ENODEV ? -ENXIO : -error));
	}
	error = devm_add_action_or_reset(dev, lima_supply_release, reg);
	if (error != 0) {
		return (ERR_PTR(error));
	}
	return ((struct regulator *)reg);
}

int
lima_supply_enable(struct regulator *reg)
{

	return (-regulator_enable((regulator_t)reg));
}

int
lima_supply_disable(struct regulator *reg)
{

	return (-regulator_disable((regulator_t)reg));
}
