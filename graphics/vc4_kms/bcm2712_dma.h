/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * Cyclic memory-to-device transfers on the BCM2712 40-bit ("DMA4") channels
 * (nextbsd-kernel-extensions-graphics#138).
 *
 * Kept free of LinuxKPI and sound(4) types: the HDMI audio glue includes it,
 * and vc4_hdmi.c only hands over the DT cells.
 */

#ifndef _BCM2712_DMA_H_
#define	_BCM2712_DMA_H_

#include <sys/types.h>
#include <machine/bus.h>
#include <dev/ofw/openfirm.h>

#define	BCM2712_DMA_MAXPERIODS	16

struct bcm2712_dma_chan;

/* Runs in the controller's interrupt thread, once per finished period. */
typedef void bcm2712_dma_intr_t(void *arg);

/*
 * xref and spec are the two cells of a "dmas" entry. Returns NULL when the
 * controller has not attached or has no free channel.
 */
struct bcm2712_dma_chan *bcm2712_dma_claim(phandle_t xref, uint32_t spec,
	    bcm2712_dma_intr_t *intr, void *arg);
void	bcm2712_dma_release(struct bcm2712_dma_chan *ch);

/*
 * Plays buf (nperiods * period bytes, 32-bit words) into the device register
 * at dev_addr forever, paced by the channel's DREQ, with an interrupt after
 * each period.
 */
int	bcm2712_dma_start_cyclic(struct bcm2712_dma_chan *ch, bus_addr_t buf,
	    bus_size_t period, int nperiods, bus_addr_t dev_addr);
void	bcm2712_dma_stop(struct bcm2712_dma_chan *ch);

/* The source address the channel reads next. */
bus_addr_t bcm2712_dma_get_src(struct bcm2712_dma_chan *ch);

#endif /* _BCM2712_DMA_H_ */
