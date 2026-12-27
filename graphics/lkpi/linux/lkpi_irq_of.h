/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Tagged interrupt numbers for device-tree devices (#51), shared by
 * <linux/platform_device.h>, which makes them, and <linux/interrupt.h>,
 * whose request_irq()/enable_irq()/disable_irq() route them to lkpi_irq.c.
 * See the comment above the #include in platform_device.h.
 */
#ifndef _LINUXKPI_LINUX_LKPI_IRQ_OF_H_
#define	_LINUXKPI_LINUX_LKPI_IRQ_OF_H_

#ifndef LKPI_IRQ_OF_TAG
#define	LKPI_IRQ_OF_TAG		0x40000000u
#define	LKPI_IRQ_OF(rid)	(LKPI_IRQ_OF_TAG | (unsigned)(rid))
#define	LKPI_IRQ_IS_OF(irq)	(((unsigned)(irq) & LKPI_IRQ_OF_TAG) != 0)
#define	LKPI_IRQ_OF_RID(irq)	((int)((unsigned)(irq) & 0xffffu))
/*
 * Bits 16-29 carry a per-module slot for the device, so the number names one
 * interrupt of one device: the HVS's ch0-eof and HDMI's hpd-connected are
 * both rid 0, and enable_irq()/disable_irq(), which get only the number,
 * must find the right one (nextbsd/nextbsd#1110). Slot 0 means "unknown".
 */
#define	LKPI_IRQ_OF_SLOT_MAX	64
#define	LKPI_IRQ_OF_DEV(slot, rid) \
	(LKPI_IRQ_OF_TAG | ((unsigned)(slot) << 16) | (unsigned)(rid))
#endif

#endif /* !_LINUXKPI_LINUX_LKPI_IRQ_OF_H_ */
