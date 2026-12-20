/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * BCM2712 DMA controller, 40-bit ("DMA4") channels only
 * (nextbsd-kernel-extensions-graphics#138).
 *
 * The HDMI MAI FIFO is fed by DMA, and nothing else on NextBSD drives
 * "brcm,bcm2712-dma": the legacy bcm2835_dma(4) knows neither the 40-bit
 * channel register layout nor 2712's addressing. This driver does only what
 * a cyclic audio stream needs: claim a channel for a DREQ, run a ring of
 * control blocks, interrupt per block, stop. It lives in VideoCore6KMS
 * because the HDMI audio glue is its only client.
 *
 * Register layout and the meaning of the "dmas" cell bits follow the BCM2711
 * and BCM2712 DMA4 programming model as used by Raspberry Pi's
 * drivers/dma/bcm2835-dma.c.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/rman.h>
#include <sys/sysctl.h>

#include <machine/bus.h>

#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/ofw_bus_subr.h>
#include <dev/ofw/openfirm.h>

#include "bcm2712_dma.h"

#define	DMA_CHAN_SIZE		0x100
#define	DMA_MAXCHAN		16

/* 40-bit channel registers. */
#define	DMA40_CS		0x00
#define	DMA40_CB		0x04
#define	DMA40_DEBUG		0x0c
#define	DMA40_SRC		0x14
#define	DMA40_SRCI		0x18

#define	DMA40_CS_ACTIVE		(1u << 0)
#define	DMA40_CS_INT		(1u << 2)
#define	DMA40_CS_PROT		(3u << 8)
#define	DMA40_CS_ERR		(1u << 10)
#define	DMA40_CS_TRANSACTIONS	(1u << 25)
/* QoS, panic QoS, wait-for-writes and disable-debug come from the DT cell. */
#define	DMA40_CS_FLAGS_MASK	0x30ff0000u

#define	DMA40_DEBUG_RESET	(1u << 23)

#define	DMA40_TI_INTEN		(1u << 0)
#define	DMA40_TI_WAIT_RESP	(1u << 2)
#define	DMA40_TI_PER_MAP(x)	(((x) & 31) << 9)
#define	DMA40_TI_D_DREQ		(1u << 15)

#define	DMA40_XI_BURST_LEN(x)	(((x) & 15) << 8)
#define	DMA40_XI_INC		(1u << 12)
#define	DMA40_XI_SIZE_128	(2u << 13)
#define	DMA40_XI_ADDR_HI(a)	((uint32_t)((uint64_t)(a) >> 32) & 0xff)

/*
 * "dmas" cell: DREQ in bits 0-4, the CS flags above, and request bits the
 * Linux driver defines: no-wait-response (27), wide source (24), wide
 * destination (25) and multi-beat bursts (30).
 */
#define	SPEC_DREQ(s)		((s) & 31)
#define	SPEC_WIDE_SRC		(1u << 24)
#define	SPEC_NO_WAIT_RESP	(1u << 27)
#define	SPEC_BURST		(1u << 30)

/* Control blocks are addressed in 32-byte units. */
#define	DMA40_CB_ALIGN		32

struct dma40_cb {
	uint32_t	ti;
	uint32_t	src;
	uint32_t	srci;
	uint32_t	dst;
	uint32_t	dsti;
	uint32_t	len;
	uint32_t	next_cb;
	uint32_t	rsvd;
};

struct bcm2712_dma_softc;

struct bcm2712_dma_chan {
	struct bcm2712_dma_softc *sc;
	int			idx;		/* within this controller */
	int			hwnum;		/* SoC-wide channel number */
	bool			claimed;
	uint32_t		spec;
	bcm2712_dma_intr_t	*intr;
	void			*arg;
	struct resource		*irq_res;
	void			*irq_cookie;
	bus_dma_tag_t		cb_tag;
	bus_dmamap_t		cb_map;
	struct dma40_cb		*cbs;
	bus_addr_t		cb_paddr;
};

/* One "dma-ranges" entry of the controller's bus: DMA address -> CPU address. */
struct dma40_range {
	uint64_t		child;
	uint64_t		parent;
	uint64_t		size;
};

#define	DMA40_MAXRANGES		4

struct bcm2712_dma_softc {
	device_t		dev;
	/* Peripheral addresses as the DMA engine sees them; none on BCM2712. */
	struct dma40_range	ranges[DMA40_MAXRANGES];
	int			nranges;
	struct mtx		mtx;
	struct resource		*mem_res;
	int			nchan;
	struct bcm2712_dma_chan	chan[DMA_MAXCHAN];
};

/*
 * ocd_data is the mask of the 40-bit channels. BCM2712 has channels 6 to 11;
 * BCM2711 has 11 to 14, in the second DMA node (dma@7e007b00) whose legacy
 * sibling bcm2835_dma(4) already owns. HDMI audio takes the 40-bit channels
 * on both, with the same register layout.
 */
static struct ofw_compat_data compat_data[] = {
	{ "brcm,bcm2712-dma",	0x0fc0 },
	{ "brcm,bcm2711-dma",	0x7800 },
	{ NULL,			0 }
};

static driver_t bcm2712_dma_driver;

/*
 * Safe mode for bisecting memory corruption on a new board: with 0 no stream
 * ever starts the engine, so HDMI audio is silent but nothing is written.
 */
static int bcm2712_dma_enable = 1;
SYSCTL_DECL(_hw_vc4_kms);
SYSCTL_INT(_hw_vc4_kms, OID_AUTO, hdmi_audio_dma, CTLFLAG_RWTUN,
    &bcm2712_dma_enable, 0, "Let HDMI audio start its DMA engine");

/*
 * Read the "dma-ranges" of the bus the controller sits on. On BCM2711 the 40-bit
 * engines live under /scb, which sees the low peripherals (CPU 0xfc000000)
 * at 0x47c000000, not at the CPU address that a register resource gives. RAM
 * is an identity entry, so only a peripheral address needs the translation.
 */
static int
bcm2712_dma_read_ranges(struct bcm2712_dma_softc *sc, phandle_t node)
{
	phandle_t bus, root;
	pcell_t cells[DMA40_MAXRANGES * 6];
	pcell_t ac, pac, sz;
	ssize_t len;
	int i, n;

	bus = OF_parent(node);
	root = OF_parent(bus);
	if (bus == 0 || root == 0 ||
	    OF_getencprop(bus, "#address-cells", &ac, sizeof(ac)) != sizeof(ac) ||
	    OF_getencprop(bus, "#size-cells", &sz, sizeof(sz)) != sizeof(sz) ||
	    OF_getencprop(root, "#address-cells", &pac, sizeof(pac)) !=
	    sizeof(pac) || ac != 2 || pac != 2 || sz != 2) {
		return (ENXIO);
	}
	len = OF_getencprop(bus, "dma-ranges", cells, sizeof(cells));
	if (len <= 0 || len % (6 * sizeof(pcell_t)) != 0) {
		return (ENXIO);
	}
	n = len / (6 * sizeof(pcell_t));
	for (i = 0; i < n; i++) {
		sc->ranges[i].child = ((uint64_t)cells[6 * i] << 32) |
		    cells[6 * i + 1];
		sc->ranges[i].parent = ((uint64_t)cells[6 * i + 2] << 32) |
		    cells[6 * i + 3];
		sc->ranges[i].size = ((uint64_t)cells[6 * i + 4] << 32) |
		    cells[6 * i + 5];
	}
	sc->nranges = n;
	return (0);
}

/* CPU physical address to what the DMA engine must be programmed with. */
static uint64_t
bcm2712_dma_to_bus(struct bcm2712_dma_softc *sc, uint64_t cpu)
{
	int i;

	for (i = 0; i < sc->nranges; i++) {
		if (cpu >= sc->ranges[i].parent &&
		    cpu - sc->ranges[i].parent < sc->ranges[i].size) {
			return (sc->ranges[i].child +
			    (cpu - sc->ranges[i].parent));
		}
	}
	return (cpu);
}

static inline uint32_t
chan_read(struct bcm2712_dma_chan *ch, bus_size_t reg)
{

	return (bus_read_4(ch->sc->mem_res, ch->idx * DMA_CHAN_SIZE + reg));
}

static inline void
chan_write(struct bcm2712_dma_chan *ch, bus_size_t reg, uint32_t val)
{

	bus_write_4(ch->sc->mem_res, ch->idx * DMA_CHAN_SIZE + reg, val);
}

static void
bcm2712_dma_cb_load(void *arg, bus_dma_segment_t *segs, int nseg, int error)
{

	if (error == 0) {
		*(bus_addr_t *)arg = segs[0].ds_addr;
	}
}

static void
bcm2712_dma_intr(void *arg)
{
	struct bcm2712_dma_chan *ch = arg;
	uint32_t cs;

	cs = chan_read(ch, DMA40_CS);
	if ((cs & DMA40_CS_INT) == 0) {
		return;
	}
	/* INT is write-one-to-clear; writing ACTIVE back keeps the ring running. */
	chan_write(ch, DMA40_CS, DMA40_CS_INT | DMA40_CS_ACTIVE |
	    DMA40_CS_PROT | (ch->spec & DMA40_CS_FLAGS_MASK));
	if ((cs & DMA40_CS_ERR) != 0) {
		device_printf(ch->sc->dev, "channel %d error, debug 0x%08x\n",
		    ch->hwnum, chan_read(ch, DMA40_DEBUG));
	}
	if (ch->intr != NULL) {
		ch->intr(ch->arg);
	}
}

static int
bcm2712_dma_probe(device_t dev)
{

	if (!ofw_bus_status_okay(dev)) {
		return (ENXIO);
	}
	if (ofw_bus_search_compatible(dev, compat_data)->ocd_data == 0) {
		return (ENXIO);
	}
	device_set_desc(dev, "BCM2711/BCM2712 DMA controller (40-bit channels)");
	return (BUS_PROBE_DEFAULT);
}

static int
bcm2712_dma_detach(device_t dev)
{
	struct bcm2712_dma_softc *sc = device_get_softc(dev);
	struct bcm2712_dma_chan *ch;
	int i;

	for (i = 0; i < sc->nchan; i++) {
		ch = &sc->chan[i];
		if (ch->claimed) {
			return (EBUSY);
		}
	}
	OF_device_register_xref(OF_xref_from_node(ofw_bus_get_node(dev)),
	    NULL);
	for (i = 0; i < sc->nchan; i++) {
		ch = &sc->chan[i];
		if (ch->irq_cookie != NULL) {
			bus_teardown_intr(dev, ch->irq_res, ch->irq_cookie);
		}
		if (ch->irq_res != NULL) {
			bus_release_resource(dev, SYS_RES_IRQ, i, ch->irq_res);
		}
		if (ch->cbs != NULL) {
			bus_dmamap_unload(ch->cb_tag, ch->cb_map);
			bus_dmamem_free(ch->cb_tag, ch->cbs, ch->cb_map);
		}
		if (ch->cb_tag != NULL) {
			bus_dma_tag_destroy(ch->cb_tag);
		}
	}
	if (sc->mem_res != NULL) {
		bus_release_resource(dev, SYS_RES_MEMORY, 0, sc->mem_res);
	}
	mtx_destroy(&sc->mtx);
	return (0);
}

static int
bcm2712_dma_chan_setup(struct bcm2712_dma_softc *sc, int idx, int hwnum)
{
	struct bcm2712_dma_chan *ch = &sc->chan[idx];
	device_t dev = sc->dev;
	int error, rid;

	ch->sc = sc;
	ch->idx = idx;
	ch->hwnum = hwnum;

	rid = idx;
	ch->irq_res = bus_alloc_resource_any(dev, SYS_RES_IRQ, &rid,
	    RF_ACTIVE | RF_SHAREABLE);
	if (ch->irq_res == NULL) {
		device_printf(dev, "no interrupt for channel %d\n", hwnum);
		return (ENXIO);
	}
	error = bus_setup_intr(dev, ch->irq_res, INTR_TYPE_AV | INTR_MPSAFE,
	    NULL, bcm2712_dma_intr, ch, &ch->irq_cookie);
	if (error != 0) {
		device_printf(dev, "cannot set up interrupt for channel %d\n",
		    hwnum);
		return (error);
	}

	error = bus_dma_tag_create(bus_get_dma_tag(dev), DMA40_CB_ALIGN, 0,
	    BUS_SPACE_MAXADDR, BUS_SPACE_MAXADDR, NULL, NULL,
	    sizeof(struct dma40_cb) * BCM2712_DMA_MAXPERIODS, 1,
	    sizeof(struct dma40_cb) * BCM2712_DMA_MAXPERIODS, 0, NULL, NULL,
	    &ch->cb_tag);
	if (error != 0) {
		return (error);
	}
	error = bus_dmamem_alloc(ch->cb_tag, (void **)&ch->cbs,
	    BUS_DMA_WAITOK | BUS_DMA_COHERENT | BUS_DMA_ZERO, &ch->cb_map);
	if (error != 0) {
		return (error);
	}
	error = bus_dmamap_load(ch->cb_tag, ch->cb_map, ch->cbs,
	    sizeof(struct dma40_cb) * BCM2712_DMA_MAXPERIODS,
	    bcm2712_dma_cb_load, &ch->cb_paddr, BUS_DMA_NOWAIT);
	if (error != 0) {
		return (error);
	}
	return (0);
}

static int
bcm2712_dma_attach(device_t dev)
{
	struct bcm2712_dma_softc *sc = device_get_softc(dev);
	phandle_t node = ofw_bus_get_node(dev);
	uint32_t mask;
	int error, first, i, rid;

	sc->dev = dev;
	mtx_init(&sc->mtx, device_get_nameunit(dev), NULL, MTX_DEF);

	if (OF_getencprop(node, "brcm,dma-channel-mask", &mask,
	    sizeof(mask)) != sizeof(mask)) {
		device_printf(dev, "no brcm,dma-channel-mask\n");
		error = ENXIO;
		goto fail;
	}

	rid = 0;
	sc->mem_res = bus_alloc_resource_any(dev, SYS_RES_MEMORY, &rid,
	    RF_ACTIVE);
	if (sc->mem_res == NULL) {
		device_printf(dev, "cannot map registers\n");
		error = ENXIO;
		goto fail;
	}

	/* One instance covers a slice of the SoC's channels, 0x100 apart. */
	first = (rman_get_start(sc->mem_res) / DMA_CHAN_SIZE) & 0xf;
	sc->nchan = MIN(rman_get_size(sc->mem_res) / DMA_CHAN_SIZE,
	    DMA_MAXCHAN);
	mask &= ofw_bus_search_compatible(dev, compat_data)->ocd_data;
	/*
	 * BCM2711 only: the register addresses the engine is given are not the
	 * CPU's. A CPU address there reaches nothing, or aliases into RAM.
	 */
	if (ofw_bus_is_compatible(dev, "brcm,bcm2711-dma")) {
		error = bcm2712_dma_read_ranges(sc, node);
		if (error != 0) {
			device_printf(dev, "no usable dma-ranges\n");
			goto fail;
		}
	}
	if ((mask & (((1u << sc->nchan) - 1) << first)) == 0) {
		/* Only legacy channels here; leave them to whoever owns them. */
		error = ENXIO;
		goto fail;
	}

	for (i = 0; i < sc->nchan; i++) {
		if ((mask & (1u << (first + i))) == 0) {
			continue;
		}
		error = bcm2712_dma_chan_setup(sc, i, first + i);
		if (error != 0) {
			goto fail;
		}
	}

	OF_device_register_xref(OF_xref_from_node(node), dev);
	return (0);

fail:
	bcm2712_dma_detach(dev);
	return (error);
}

struct bcm2712_dma_chan *
bcm2712_dma_claim(phandle_t xref, uint32_t spec, bcm2712_dma_intr_t *intr,
    void *arg)
{
	struct bcm2712_dma_softc *sc;
	struct bcm2712_dma_chan *ch;
	device_t dev;
	int i;

	dev = OF_device_from_xref(xref);
	if (dev == NULL || device_get_driver(dev) != &bcm2712_dma_driver) {
		return (NULL);
	}
	sc = device_get_softc(dev);

	mtx_lock(&sc->mtx);
	for (i = sc->nchan - 1; i >= 0; i--) {
		ch = &sc->chan[i];
		if (ch->cbs != NULL && !ch->claimed) {
			break;
		}
	}
	if (i < 0) {
		mtx_unlock(&sc->mtx);
		return (NULL);
	}
	ch->claimed = true;
	ch->spec = spec;
	ch->intr = intr;
	ch->arg = arg;
	mtx_unlock(&sc->mtx);
	return (ch);
}

void
bcm2712_dma_release(struct bcm2712_dma_chan *ch)
{
	struct bcm2712_dma_softc *sc = ch->sc;

	bcm2712_dma_stop(ch);
	mtx_lock(&sc->mtx);
	ch->intr = NULL;
	ch->arg = NULL;
	ch->claimed = false;
	mtx_unlock(&sc->mtx);
}

int
bcm2712_dma_start_cyclic(struct bcm2712_dma_chan *ch, bus_addr_t buf,
    bus_size_t period, int nperiods, bus_addr_t dev_addr)
{
	struct dma40_cb *cb;
	bus_addr_t src;
	uint64_t dst;
	uint32_t burst, srci, ti;
	int i;

	if (nperiods < 1 || nperiods > BCM2712_DMA_MAXPERIODS ||
	    period == 0 || period > UINT32_MAX) {
		return (EINVAL);
	}

	if (bcm2712_dma_enable == 0) {
		return (ENODEV);
	}
	dst = bcm2712_dma_to_bus(ch->sc, dev_addr);
	burst = (ch->spec & SPEC_BURST) != 0 ? DMA40_XI_BURST_LEN(3) : 0;
	ti = DMA40_TI_INTEN | DMA40_TI_D_DREQ |
	    DMA40_TI_PER_MAP(SPEC_DREQ(ch->spec));
	if ((ch->spec & SPEC_NO_WAIT_RESP) == 0) {
		ti |= DMA40_TI_WAIT_RESP;
	}
	srci = DMA40_XI_INC | burst;
	if ((ch->spec & SPEC_WIDE_SRC) != 0) {
		srci |= DMA40_XI_SIZE_128;
	}

	for (i = 0; i < nperiods; i++) {
		cb = &ch->cbs[i];
		src = buf + (bus_addr_t)i * period;
		cb->ti = ti;
		cb->src = (uint32_t)src;
		cb->srci = DMA40_XI_ADDR_HI(src) | srci;
		cb->dst = (uint32_t)dst;
		cb->dsti = DMA40_XI_ADDR_HI(dst) | burst;
		cb->len = (uint32_t)period;
		cb->next_cb = (uint32_t)((ch->cb_paddr +
		    ((i + 1) % nperiods) * sizeof(*cb)) / DMA40_CB_ALIGN);
		cb->rsvd = 0;
	}
	bus_dmamap_sync(ch->cb_tag, ch->cb_map, BUS_DMASYNC_PREWRITE);

	chan_write(ch, DMA40_CB, (uint32_t)(ch->cb_paddr / DMA40_CB_ALIGN));
	chan_write(ch, DMA40_CS, DMA40_CS_ACTIVE | DMA40_CS_PROT |
	    (ch->spec & DMA40_CS_FLAGS_MASK));
	return (0);
}

void
bcm2712_dma_stop(struct bcm2712_dma_chan *ch)
{
	int timeout;

	if (chan_read(ch, DMA40_CB) == 0) {
		return;
	}

	chan_write(ch, DMA40_CS, chan_read(ch, DMA40_CS) & ~DMA40_CS_ACTIVE);
	/* Outstanding AXI transactions must drain before the reset. */
	for (timeout = 10000; timeout > 0; timeout--) {
		if ((chan_read(ch, DMA40_CS) & DMA40_CS_TRANSACTIONS) == 0) {
			break;
		}
		DELAY(1);
	}
	if (timeout == 0) {
		device_printf(ch->sc->dev,
		    "channel %d did not drain, cs 0x%08x\n", ch->hwnum,
		    chan_read(ch, DMA40_CS));
	}
	chan_write(ch, DMA40_CS, DMA40_CS_PROT);
	chan_write(ch, DMA40_DEBUG,
	    chan_read(ch, DMA40_DEBUG) | DMA40_DEBUG_RESET);
}

bus_addr_t
bcm2712_dma_get_src(struct bcm2712_dma_chan *ch)
{
	uint32_t hi, lo;

	lo = chan_read(ch, DMA40_SRC);
	hi = chan_read(ch, DMA40_SRCI) & 0xff;
	return (((bus_addr_t)hi << 32) | lo);
}

static device_method_t bcm2712_dma_methods[] = {
	DEVMETHOD(device_probe,		bcm2712_dma_probe),
	DEVMETHOD(device_attach,	bcm2712_dma_attach),
	DEVMETHOD(device_detach,	bcm2712_dma_detach),
	DEVMETHOD_END
};

static driver_t bcm2712_dma_driver = {
	"bcm2712_dma",
	bcm2712_dma_methods,
	sizeof(struct bcm2712_dma_softc),
};

/* Ahead of the HDMI controllers, so a channel is there when audio asks. */
EARLY_DRIVER_MODULE(bcm2712_dma, simplebus, bcm2712_dma_driver, 0, 0,
    BUS_PASS_RESOURCE + BUS_PASS_ORDER_MIDDLE);
