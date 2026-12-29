/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/* Linux's regulator consumer calls, see <linux/regulator/consumer.h>. */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>

#include <linux/device.h>
#include <linux/err.h>
#include <linux/regulator/consumer.h>
/* The framework's functions of the same names are meant from here on. */
#undef regulator_enable
#undef regulator_disable

#include <dev/ofw/ofw_bus.h>
#include <dev/regulator/regulator.h>

/*
 * Linux hands out a dummy for a supply the device tree does not name, on the
 * assumption that it is always on. This does not: the caller named a supply it
 * needs, and a missing one is more likely a regulator without a driver.
 */
struct regulator *
lkpi_regulator_get(struct device *dev, const char *id)
{
	char prop[64];
	regulator_t reg;
	int error;

	snprintf(prop, sizeof(prop), "%s-supply", id);
	error = regulator_get_by_ofw_property(dev->bsddev,
	    ofw_bus_get_node(dev->bsddev), prop, &reg);
	if (error != 0) {
		device_printf(dev->bsddev, "no regulator for %s: %d\n", prop,
		    error);
		return (ERR_PTR(-error));
	}
	return ((struct regulator *)reg);
}

int
lkpi_regulator_enable(struct regulator *reg)
{

	return (-regulator_enable((regulator_t)reg));
}

int
lkpi_regulator_disable(struct regulator *reg)
{

	return (-regulator_disable((regulator_t)reg));
}
