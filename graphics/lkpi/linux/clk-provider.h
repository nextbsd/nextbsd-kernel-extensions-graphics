/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/clk-provider.h>: clocks a driver implements itself, for its own use.
 *
 * Not registered with FreeBSD's clock framework. A clock domain there cannot
 * be destroyed, so a module that created one could never go away, and no other
 * driver refers to these clocks. A clock made here is a rate divider with one
 * or more parents from the framework.
 *
 * The parent's rate is fixed as far as these clocks are concerned:
 * clk_hw_round_rate() on a parent returns the rate it runs at. The framework
 * cannot say what a request would be rounded to (clk_test_freq() takes the
 * rate by value), and in the one user, sun4i_kms, the parent PLL is shared
 * with clocks that must not move. CLK_SET_RATE_PARENT is accepted and not
 * acted on.
 *
 * A module that uses such a clock is compiled with -DLKPI_CLK_PROVIDER, which
 * makes <linux/clk.h> tell the two kinds of struct clk apart.
 */
#ifndef _LKPI_LINUX_CLK_PROVIDER_H_
#define	_LKPI_LINUX_CLK_PROVIDER_H_

#ifndef LKPI_CLK_PROVIDER
#error "compile with -DLKPI_CLK_PROVIDER"
#endif

#include <linux/bitops.h>
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/types.h>

#define	clk_register	LKPI_SYM(clk_register)
#define	clk_unregister	LKPI_SYM(clk_unregister)
#define	clk_hw_get_num_parents	LKPI_SYM(clk_hw_get_num_parents)
#define	clk_hw_get_parent	LKPI_SYM(clk_hw_get_parent)
#define	clk_hw_get_parent_by_index	LKPI_SYM(clk_hw_get_parent_by_index)
#define	clk_hw_round_rate	LKPI_SYM(clk_hw_round_rate)

#define	CLK_SET_RATE_PARENT	BIT(2)

struct clk_hw;
struct lkpi_clk;

struct clk_rate_request {
	unsigned long	rate;
	unsigned long	best_parent_rate;
	struct clk_hw	*best_parent_hw;
};

struct clk_ops {
	int		(*enable)(struct clk_hw *hw);
	void		(*disable)(struct clk_hw *hw);
	int		(*is_enabled)(struct clk_hw *hw);
	unsigned long	(*recalc_rate)(struct clk_hw *hw,
			    unsigned long parent_rate);
	long		(*round_rate)(struct clk_hw *hw, unsigned long rate,
			    unsigned long *parent_rate);
	int		(*determine_rate)(struct clk_hw *hw,
			    struct clk_rate_request *req);
	int		(*set_parent)(struct clk_hw *hw, uint8_t index);
	uint8_t		(*get_parent)(struct clk_hw *hw);
	int		(*set_rate)(struct clk_hw *hw, unsigned long rate,
			    unsigned long parent_rate);
	int		(*get_phase)(struct clk_hw *hw);
	int		(*set_phase)(struct clk_hw *hw, int degrees);
};

struct clk_init_data {
	const char		*name;
	const struct clk_ops	*ops;
	const char * const	*parent_names;
	uint8_t			num_parents;
	unsigned long		flags;
};

/*
 * For a clock registered here, lkpi is set. For a parent from the framework,
 * which only exists as an argument and result of the functions below, clk is.
 */
struct clk_hw {
	struct lkpi_clk			*lkpi;
	struct clk			*clk;
	const struct clk_init_data	*init;
};

struct clk *clk_register(struct device *dev, struct clk_hw *hw);
void	clk_unregister(struct clk *clk);
unsigned int clk_hw_get_num_parents(const struct clk_hw *hw);
struct clk_hw *clk_hw_get_parent(const struct clk_hw *hw);
struct clk_hw *clk_hw_get_parent_by_index(const struct clk_hw *hw,
	    unsigned int index);
unsigned long clk_hw_round_rate(struct clk_hw *hw, unsigned long rate);

/*
 * No automatic release, the same bargain as devm_clk_get(): the clock lives
 * until the driver goes.
 */
#define	devm_clk_register(dev, hw)	clk_register((dev), (hw))

#endif /* _LKPI_LINUX_CLK_PROVIDER_H_ */
