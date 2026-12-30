/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/* Clocks a driver implements itself, see <linux/clk-provider.h>. */

#include <sys/param.h>
#include <sys/systm.h>

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/lockdep.h>
#include <linux/mutex.h>
#include <linux/slab.h>

#define	LKPI_CLK_PARENTS_MAX	2

struct lkpi_clk {
	struct clk_hw		*hw;
	const struct clk_ops	*ops;
	struct mutex		 lock;
	unsigned int		 enable_cnt;
	unsigned int		 num_parents;
	unsigned int		 parent;	/* index of the one in use */
	struct clk_hw		 parents[LKPI_CLK_PARENTS_MAX];
};

struct clk *
clk_register(struct device *dev, struct clk_hw *hw)
{
	const struct clk_init_data *init = hw->init;
	struct lkpi_clk *c;
	clk_t parent;
	unsigned int i;
	int error;

	if (init->num_parents == 0 ||
	    init->num_parents > LKPI_CLK_PARENTS_MAX) {
		return (ERR_PTR(-EINVAL));
	}
	c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (c == NULL) {
		return (ERR_PTR(-ENOMEM));
	}
	for (i = 0; i < init->num_parents; i++) {
		error = clk_get_by_name(dev->bsddev, init->parent_names[i],
		    &parent);
		if (error != 0) {
			device_printf(dev->bsddev, "clock %s has no parent %s\n",
			    init->name, init->parent_names[i]);
			while (i-- > 0) {
				clk_put(c->parents[i].clk);
			}
			kfree(c);
			return (ERR_PTR(-error));
		}
		c->parents[i].clk = (struct clk *)parent;
	}
	mutex_init(&c->lock);
	c->hw = hw;
	c->ops = init->ops;
	c->num_parents = init->num_parents;
	hw->lkpi = c;
	/* Points into the caller's stack. */
	hw->init = NULL;
	return (lkpi_clk_tag(c));
}

void
clk_unregister(struct clk *clk)
{
	struct lkpi_clk *c;
	unsigned int i;

	if (IS_ERR_OR_NULL(clk)) {
		return;
	}
	c = lkpi_clk_untag(clk);
	while (c->enable_cnt > 0) {
		lkpi_clk_disable(c);
	}
	for (i = 0; i < c->num_parents; i++) {
		clk_put(c->parents[i].clk);
	}
	c->hw->lkpi = NULL;
	mutex_destroy(&c->lock);
	kfree(c);
}

int
lkpi_clk_enable(struct lkpi_clk *c)
{
	int error;

	mutex_lock(&c->lock);
	error = 0;
	if (c->enable_cnt == 0) {
		/* Not at registration: the block may have no bus clock yet. */
		if (c->ops->get_parent != NULL) {
			c->parent = c->ops->get_parent(c->hw);
			if (c->parent >= c->num_parents) {
				c->parent = 0;
			}
		}
		error = clk_prepare_enable(c->parents[c->parent].clk);
		if (error == 0 && c->ops->enable != NULL) {
			error = c->ops->enable(c->hw);
			if (error != 0) {
				clk_disable_unprepare(
				    c->parents[c->parent].clk);
			}
		}
	}
	if (error == 0) {
		c->enable_cnt++;
	}
	mutex_unlock(&c->lock);
	return (error);
}

void
lkpi_clk_disable(struct lkpi_clk *c)
{

	mutex_lock(&c->lock);
	if (c->enable_cnt > 0 && --c->enable_cnt == 0) {
		if (c->ops->disable != NULL) {
			c->ops->disable(c->hw);
		}
		clk_disable_unprepare(c->parents[c->parent].clk);
	}
	mutex_unlock(&c->lock);
}

unsigned long
lkpi_clk_get_rate(struct lkpi_clk *c)
{

	return (c->ops->recalc_rate(c->hw,
	    clk_get_rate(c->parents[c->parent].clk)));
}

/* The parent is never changed and never retuned, see <linux/clk-provider.h>. */
static long
lkpi_clk_round(struct lkpi_clk *c, unsigned long rate)
{
	struct clk_rate_request req;
	unsigned long parent_rate;
	int error;

	lockdep_assert_held(&c->lock);
	if (c->ops->determine_rate == NULL) {
		parent_rate = clk_get_rate(c->parents[c->parent].clk);
		return (c->ops->round_rate(c->hw, rate, &parent_rate));
	}
	memset(&req, 0, sizeof(req));
	req.rate = rate;
	error = c->ops->determine_rate(c->hw, &req);
	if (error != 0) {
		return (error);
	}
	if (req.best_parent_hw != &c->parents[c->parent]) {
		return (-EOPNOTSUPP);
	}
	return (req.rate);
}

long
clk_round_rate(struct clk *clk, unsigned long rate)
{
	struct lkpi_clk *c;
	long rounded;

	if (!lkpi_clk_is_ours(clk)) {
		return (-EOPNOTSUPP);
	}
	c = lkpi_clk_untag(clk);
	mutex_lock(&c->lock);
	rounded = lkpi_clk_round(c, rate);
	mutex_unlock(&c->lock);
	return (rounded);
}

int
lkpi_clk_set_rate(struct lkpi_clk *c, unsigned long rate)
{
	long rounded;
	int error;

	mutex_lock(&c->lock);
	rounded = lkpi_clk_round(c, rate);
	if (rounded > 0) {
		error = c->ops->set_rate(c->hw, rounded,
		    clk_get_rate(c->parents[c->parent].clk));
	} else {
		error = rounded < 0 ? (int)rounded : -EINVAL;
	}
	mutex_unlock(&c->lock);
	return (error);
}

unsigned int
clk_hw_get_num_parents(const struct clk_hw *hw)
{

	return (hw->lkpi->num_parents);
}

struct clk_hw *
clk_hw_get_parent_by_index(const struct clk_hw *hw, unsigned int index)
{

	if (index >= hw->lkpi->num_parents) {
		return (NULL);
	}
	return (&hw->lkpi->parents[index]);
}

struct clk_hw *
clk_hw_get_parent(const struct clk_hw *hw)
{

	return (clk_hw_get_parent_by_index(hw, hw->lkpi->parent));
}

unsigned long
clk_hw_round_rate(struct clk_hw *hw, unsigned long rate __unused)
{

	return (clk_get_rate(hw->clk));
}
