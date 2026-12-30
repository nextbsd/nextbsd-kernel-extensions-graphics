/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <linux/of_graph.h> over FreeBSD's OFW interface: the ports and endpoints of
 * a video pipeline, as described in the device tree. Module-private like the
 * rest of this directory, see <linux/of.h>.
 */
#ifndef _LKPI_LINUX_OF_GRAPH_H_
#define	_LKPI_LINUX_OF_GRAPH_H_

#include <linux/of.h>

#define	of_graph_is_present	LKPI_SYM(of_graph_is_present)
#define	of_graph_parse_endpoint	LKPI_SYM(of_graph_parse_endpoint)
#define	of_graph_get_port_by_id	LKPI_SYM(of_graph_get_port_by_id)
#define	of_graph_get_next_endpoint	LKPI_SYM(of_graph_get_next_endpoint)
#define	of_graph_get_endpoint_by_regs	LKPI_SYM(of_graph_get_endpoint_by_regs)
#define	of_graph_get_remote_endpoint	LKPI_SYM(of_graph_get_remote_endpoint)
#define	of_graph_get_remote_port	LKPI_SYM(of_graph_get_remote_port)
#define	of_graph_get_remote_port_parent	LKPI_SYM(of_graph_get_remote_port_parent)
#define	of_graph_get_remote_node	LKPI_SYM(of_graph_get_remote_node)

struct of_endpoint {
	unsigned int		 port;
	unsigned int		 id;
	const struct device_node *local_node;
};

bool	of_graph_is_present(const struct device_node *node);
int	of_graph_parse_endpoint(const struct device_node *node,
	    struct of_endpoint *endpoint);
struct device_node *of_graph_get_port_by_id(struct device_node *node,
	    uint32_t id);
struct device_node *of_graph_get_next_endpoint(const struct device_node *parent,
	    struct device_node *prev);
struct device_node *of_graph_get_endpoint_by_regs(
	    const struct device_node *parent, int port_reg, int reg);
struct device_node *of_graph_get_remote_endpoint(
	    const struct device_node *node);
struct device_node *of_graph_get_remote_port(const struct device_node *node);
struct device_node *of_graph_get_remote_port_parent(
	    const struct device_node *node);
struct device_node *of_graph_get_remote_node(const struct device_node *node,
	    uint32_t port, uint32_t endpoint);

#define	for_each_endpoint_of_node(parent, child)			\
	for (child = of_graph_get_next_endpoint(parent, NULL);		\
	    child != NULL;						\
	    child = of_graph_get_next_endpoint(parent, child))

#endif /* _LKPI_LINUX_OF_GRAPH_H_ */
