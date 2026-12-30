/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * Ports and endpoints of the device-tree graph, see <linux/of_graph.h>.
 *
 *	device { ports { port@1 { endpoint@0 { remote-endpoint = <&x>; }; }; }; };
 *
 * The "ports" level is optional.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>

#include <dev/ofw/openfirm.h>

#include <linux/errno.h>
#include <linux/of.h>
#include <linux/of_graph.h>

/* The node whose children are the ports. */
static struct device_node *
of_graph_ports(const struct device_node *node)
{
	struct device_node *child;

	for_each_child_of_node(node, child) {
		if (of_node_name_eq(child, "ports")) {
			return (child);
		}
	}
	return (lkpi_of_node_intern(node->node));
}

static struct device_node *
of_graph_parent(const struct device_node *node)
{
	phandle_t parent;

	parent = OF_parent((phandle_t)node->node);
	return (parent != 0 ? lkpi_of_node_intern(parent) : NULL);
}

static struct device_node *
of_graph_next_named(const struct device_node *parent, struct device_node *prev,
    const char *name)
{
	struct device_node *child;

	child = prev;
	do {
		child = of_get_next_child(parent, child);
	} while (child != NULL && !of_node_name_eq(child, name));
	return (child);
}

/* A port or endpoint without reg is the only one there is: number 0. */
static uint32_t
of_graph_reg(const struct device_node *node)
{
	uint32_t reg;

	if (of_property_read_u32(node, "reg", &reg) != 0) {
		return (0);
	}
	return (reg);
}

bool
of_graph_is_present(const struct device_node *node)
{

	if (node == NULL) {
		return (false);
	}
	return (of_graph_next_named(of_graph_ports(node), NULL, "port") !=
	    NULL);
}

int
of_graph_parse_endpoint(const struct device_node *node,
    struct of_endpoint *endpoint)
{
	struct device_node *port;

	memset(endpoint, 0, sizeof(*endpoint));
	port = of_graph_parent(node);
	if (port == NULL) {
		return (-EINVAL);
	}
	endpoint->local_node = node;
	endpoint->port = of_graph_reg(port);
	endpoint->id = of_graph_reg(node);
	return (0);
}

struct device_node *
of_graph_get_port_by_id(struct device_node *node, uint32_t id)
{
	struct device_node *ports, *port;

	if (node == NULL) {
		return (NULL);
	}
	ports = of_graph_ports(node);
	port = NULL;
	while ((port = of_graph_next_named(ports, port, "port")) != NULL) {
		if (of_graph_reg(port) == id) {
			break;
		}
	}
	return (port);
}

struct device_node *
of_graph_get_next_endpoint(const struct device_node *parent,
    struct device_node *prev)
{
	struct device_node *ports, *port, *ep;

	if (parent == NULL) {
		return (NULL);
	}
	/* A port may be passed in place of the device, and is by drm_of.c. */
	if (of_node_name_eq(parent, "port")) {
		return (of_graph_next_named(parent, prev, "endpoint"));
	}

	ports = of_graph_ports(parent);
	if (prev != NULL) {
		port = of_graph_parent(prev);
		ep = of_graph_next_named(port, prev, "endpoint");
	} else {
		port = NULL;
		ep = NULL;
	}
	while (ep == NULL) {
		port = of_graph_next_named(ports, port, "port");
		if (port == NULL) {
			return (NULL);
		}
		ep = of_graph_next_named(port, NULL, "endpoint");
	}
	return (ep);
}

/* -1 matches any port or endpoint. */
struct device_node *
of_graph_get_endpoint_by_regs(const struct device_node *parent, int port_reg,
    int reg)
{
	struct of_endpoint endpoint;
	struct device_node *ep;

	for_each_endpoint_of_node(parent, ep) {
		if (of_graph_parse_endpoint(ep, &endpoint) != 0) {
			continue;
		}
		if ((port_reg == -1 || endpoint.port == (unsigned)port_reg) &&
		    (reg == -1 || endpoint.id == (unsigned)reg)) {
			return (ep);
		}
	}
	return (NULL);
}

struct device_node *
of_graph_get_remote_endpoint(const struct device_node *node)
{

	return (of_parse_phandle(node, "remote-endpoint", 0));
}

struct device_node *
of_graph_get_remote_port(const struct device_node *node)
{
	struct device_node *remote;

	remote = of_graph_get_remote_endpoint(node);
	return (remote != NULL ? of_graph_parent(remote) : NULL);
}

struct device_node *
of_graph_get_remote_port_parent(const struct device_node *node)
{
	struct device_node *port, *parent;

	port = of_graph_get_remote_port(node);
	if (port == NULL) {
		return (NULL);
	}
	parent = of_graph_parent(port);
	if (parent != NULL && of_node_name_eq(parent, "ports")) {
		parent = of_graph_parent(parent);
	}
	return (parent);
}

struct device_node *
of_graph_get_remote_node(const struct device_node *node, uint32_t port,
    uint32_t endpoint)
{
	struct device_node *ep, *remote;

	ep = of_graph_get_endpoint_by_regs(node, (int)port, (int)endpoint);
	if (ep == NULL) {
		return (NULL);
	}
	remote = of_graph_get_remote_port_parent(ep);
	if (remote == NULL || !of_device_is_available(remote)) {
		return (NULL);
	}
	return (remote);
}
