/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/regulator/consumer.h> over FreeBSD's regulator framework.
 *
 * Both define regulator_enable() and regulator_disable(), with different
 * types, so the bodies live in lkpi_regulator.c and only the Linux spelling is
 * visible here.
 */
#ifndef _LKPI_LINUX_REGULATOR_CONSUMER_H_
#define	_LKPI_LINUX_REGULATOR_CONSUMER_H_

#include <linux/device.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/suspend.h>

#define	lkpi_regulator_get	LKPI_SYM(lkpi_regulator_get)
#define	lkpi_regulator_enable	LKPI_SYM(lkpi_regulator_enable)
#define	lkpi_regulator_disable	LKPI_SYM(lkpi_regulator_disable)

struct regulator;

struct regulator *lkpi_regulator_get(struct device *dev, const char *id);
int	lkpi_regulator_enable(struct regulator *reg);
int	lkpi_regulator_disable(struct regulator *reg);

#define	devm_regulator_get(dev, id)	lkpi_regulator_get((dev), (id))
#define	regulator_enable(reg)		lkpi_regulator_enable(reg)
#define	regulator_disable(reg)		lkpi_regulator_disable(reg)

#endif /* _LKPI_LINUX_REGULATOR_CONSUMER_H_ */
