/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/* Memory-mapped register maps, see <linux/regmap.h>. */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/lock.h>
#include <sys/mutex.h>

#include <linux/errno.h>
#include <linux/io.h>
#include <linux/regmap.h>
#include <linux/slab.h>

struct regmap {
	struct mtx	 lock;		/* read-modify-write */
	uint8_t __iomem	*regs;
	unsigned int	 width;		/* of a register, in bytes */
	unsigned int	 stride;
	unsigned int	 max_register;
};

struct regmap *
devm_regmap_init_mmio(struct device *dev, void __iomem *regs,
    const struct regmap_config *config)
{
	struct regmap *map;

	if (config->val_bits != 8 && config->val_bits != 32) {
		return (ERR_PTR(-EINVAL));
	}
	map = devm_kzalloc(dev, sizeof(*map), GFP_KERNEL);
	if (map == NULL) {
		return (ERR_PTR(-ENOMEM));
	}
	mtx_init(&map->lock, "lkpi regmap", NULL, MTX_DEF);
	map->regs = regs;
	map->width = config->val_bits / 8;
	map->stride = config->reg_stride != 0 ? config->reg_stride : 1;
	map->max_register = config->max_register;
	return (map);
}

static bool
regmap_reg_ok(const struct regmap *map, unsigned int reg)
{

	return (reg % map->stride == 0 &&
	    (map->max_register == 0 || reg <= map->max_register));
}

static unsigned int
regmap_raw_read(struct regmap *map, unsigned int reg)
{

	if (map->width == 1) {
		return (readb(map->regs + reg));
	}
	return (readl(map->regs + reg));
}

static void
regmap_raw_write(struct regmap *map, unsigned int reg, unsigned int val)
{

	if (map->width == 1) {
		writeb(val, map->regs + reg);
	} else {
		writel(val, map->regs + reg);
	}
}

int
regmap_read(struct regmap *map, unsigned int reg, unsigned int *val)
{

	if (!regmap_reg_ok(map, reg)) {
		return (-EIO);
	}
	*val = regmap_raw_read(map, reg);
	return (0);
}

int
regmap_write(struct regmap *map, unsigned int reg, unsigned int val)
{

	if (!regmap_reg_ok(map, reg)) {
		return (-EIO);
	}
	/* Not between the two halves of an update in another thread. */
	mtx_lock(&map->lock);
	regmap_raw_write(map, reg, val);
	mtx_unlock(&map->lock);
	return (0);
}

/* `val` is an array of registers as wide as the map's. */
int
regmap_bulk_write(struct regmap *map, unsigned int reg, const void *val,
    size_t val_count)
{
	const uint8_t *val8 = val;
	const uint32_t *val32 = val;
	size_t i;
	int error;

	for (i = 0; i < val_count; i++) {
		error = regmap_write(map, reg + i * map->stride,
		    map->width == 1 ? val8[i] : val32[i]);
		if (error != 0) {
			return (error);
		}
	}
	return (0);
}

int
lkpi_regmap_update_bits(struct regmap *map, unsigned int reg,
    unsigned int mask, unsigned int val, bool force)
{
	unsigned int new, old;

	if (!regmap_reg_ok(map, reg)) {
		return (-EIO);
	}
	mtx_lock(&map->lock);
	old = regmap_raw_read(map, reg);
	new = (old & ~mask) | (val & mask);
	if (force || new != old) {
		regmap_raw_write(map, reg, new);
	}
	mtx_unlock(&map->lock);
	return (0);
}
