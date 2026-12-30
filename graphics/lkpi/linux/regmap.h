/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/regmap.h>, memory-mapped registers only: 8 and 32 bits wide, no
 * cache. Module-private, see <linux/of.h>.
 */
#ifndef _LKPI_LINUX_REGMAP_H_
#define	_LKPI_LINUX_REGMAP_H_

#include <linux/device.h>
#include <linux/err.h>
#include <linux/iopoll.h>
#include <linux/of.h>
#include <linux/types.h>

#define	devm_regmap_init_mmio	LKPI_SYM(devm_regmap_init_mmio)
#define	regmap_read	LKPI_SYM(regmap_read)
#define	regmap_write	LKPI_SYM(regmap_write)
#define	regmap_bulk_write	LKPI_SYM(regmap_bulk_write)
#define	lkpi_regmap_update_bits	LKPI_SYM(lkpi_regmap_update_bits)

struct regmap;

/* The members a memory-mapped user sets. */
struct regmap_config {
	const char	*name;
	int		reg_bits;
	int		reg_stride;
	int		val_bits;
	unsigned int	max_register;
};

struct regmap *devm_regmap_init_mmio(struct device *dev, void __iomem *regs,
	    const struct regmap_config *config);
int	regmap_read(struct regmap *map, unsigned int reg, unsigned int *val);
int	regmap_write(struct regmap *map, unsigned int reg, unsigned int val);
int	regmap_bulk_write(struct regmap *map, unsigned int reg,
	    const void *val, size_t val_count);
int	lkpi_regmap_update_bits(struct regmap *map, unsigned int reg,
	    unsigned int mask, unsigned int val, bool force);

/* Only the second one writes a register whose value does not change. */
#define	regmap_update_bits(map, reg, mask, val)				\
	lkpi_regmap_update_bits((map), (reg), (mask), (val), false)
#define	regmap_write_bits(map, reg, mask, val)				\
	lkpi_regmap_update_bits((map), (reg), (mask), (val), true)

#define	regmap_read_poll_timeout(map, addr, val, cond, sleep_us, timeout_us) \
({									\
	int __ret, __tmp;						\
	__tmp = read_poll_timeout(regmap_read, __ret, __ret || (cond),	\
	    sleep_us, timeout_us, false, (map), (addr), &(val));	\
	__ret ?: __tmp;							\
})

#endif /* _LKPI_LINUX_REGMAP_H_ */
