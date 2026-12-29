/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * The gap between the vendored lima sources (Linux v6.12.85) and what
 * LinuxKPI plus drm-kmod 6.12-lts provide.
 *
 * Force-included from the Makefile, after ../lkpi/lkpi_drm.h. It is not a set
 * of shadowing <linux/...> headers because shadowing drm-kmod's own copies
 * silently drops what drm-kmod added to them (see v3d/v3d_compat.h).
 *
 * The shared ../lkpi files are used as they are. Whatever only lima needs is
 * here and in lima_lkpi.c, so that this driver and the display drivers can
 * change independently.
 */
#ifndef _LIMA_COMPAT_H_
#define	_LIMA_COMPAT_H_

#include <sys/types.h>
#include <sys/sysctl.h>

#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/sysfs.h>
#include <linux/clk.h>
#include <linux/reset.h>

struct regulator;
struct drm_gem_shmem_object;
struct vm_area_struct;

/*
 * module_param() expands to a tunable below _hw_lima and declares that node
 * nowhere. lima_newbus.c defines it.
 */
SYSCTL_DECL(_hw_lima);

/*
 * There is no platform bus to register with: lima_newbus.c attaches to the
 * device-tree node and calls the probe itself. The driver struct is static in
 * the vendored file, so the registration macro hands it out instead, which
 * keeps that file unmodified.
 */
struct platform_driver *lima_get_platform_driver(void);
#define	module_platform_driver(__drv)					\
	struct platform_driver *					\
	lima_get_platform_driver(void)					\
	{								\
									\
		return (&(__drv));					\
	}								\
	struct platform_driver *lima_get_platform_driver(void)

/*
 * Never called: LinuxKPI has no runtime PM and nothing suspends this device.
 * The names only have to exist for the dev_pm_ops initializer.
 */
#ifndef pm_runtime_force_suspend
#define	pm_runtime_force_suspend	NULL
#define	pm_runtime_force_resume		NULL
#endif

/*
 * Interrupts, clocks, resets, the supply and the register bank, all released
 * on detach. The shared versions do not release anything (LinuxKPI's devres
 * does not know bus resources), which makes a second load of the kext fail.
 */
int	 lima_request_irq(struct device *dev, unsigned int irq,
	    irq_handler_t handler, const char *name, void *arg);
void	 lima_free_irq(struct device *dev, unsigned int irq, void *arg);
void	 lima_synchronize_irq(unsigned int irq);
void	*lima_ioremap_resource(struct platform_device *pdev,
	    unsigned int index);
struct clk *lima_clk_get(struct device *dev, const char *id);
struct reset_control *lima_reset_get(struct device *dev);
int	 lima_reset_assert(struct reset_control *rstc);
int	 lima_reset_deassert(struct reset_control *rstc);
struct regulator *lima_supply_get(struct device *dev, const char *id);
int	 lima_supply_enable(struct regulator *reg);
int	 lima_supply_disable(struct regulator *reg);

/*
 * dma_alloc_wc() for the GPU's page tables.
 *
 * On arm64 the allocator changes the pages' attribute to write-through, which
 * the Cortex-A53 treats as non-cacheable, but pmap_change_attr() flushes the
 * cache only for VM_MEMATTR_UNCACHEABLE. Dirty lines from the pages' previous
 * use can therefore still be written back later, on top of the page table the
 * GPU is walking. Push them out first, then clear the memory again because
 * they may just have landed in it.
 */
static inline void *
lima_dma_alloc_wc(struct device *dev, size_t size, dma_addr_t *handle,
    gfp_t flag)
{
	void *mem;

	mem = linux_dma_alloc_wc(dev, size, handle, flag);
	if (mem != NULL) {
		cpu_dcache_wbinv_range(mem, size);
		memset(mem, 0, size);
		wmb();
	}
	return (mem);
}

/*
 * The error-state file. LinuxKPI turns a bin_attribute into a sysctl that
 * returns one page at most, and this device has no kobject to hang it on, so
 * a dump could not be read back. Recording dumps is off by default
 * (hw.lima.max_error_tasks=0).
 */
static inline int
lima_sysfs_create_bin_file(struct kobject *kobj __unused,
    const struct bin_attribute *attr __unused)
{

	return (0);
}

static inline void
lima_sysfs_remove_bin_file(struct kobject *kobj __unused,
    const struct bin_attribute *attr __unused)
{
}

/*
 * drm_gem_shmem_mmap() that also maps imported buffers; see lima_prime.c.
 */
int	lima_gem_shmem_mmap(struct drm_gem_shmem_object *shmem,
	    struct vm_area_struct *vma);

/*
 * The Linux names. Left out of the files that implement the functions above,
 * because FreeBSD's regulator(9) and hwreset(9) use some of the same names.
 */
#ifndef LIMA_COMPAT_IMPL
#include <drm/drm_gem_shmem_helper.h>
#include <linux/iopoll.h>
#include <linux/regulator/consumer.h>

/* LinuxKPI has the general form only. */
#ifndef readl_poll_timeout
#define	readl_poll_timeout(addr, val, cond, us, to)			\
	readx_poll_timeout(readl, (addr), (val), (cond), (us), (to))
#endif

/*
 * A shmem file's pages are a VM object here, and LinuxKPI's shmem functions
 * take that. Included first, so that only lima's own code is renamed.
 */
#include <linux/pagemap.h>
#include <linux/shmem_fs.h>
#include <linux/slab.h>
#define	address_space	vm_object
#define	f_mapping	f_shmem
/*
 * No choice of zone and no swapping to prevent: lima_newbus.c refuses a machine
 * with memory above 4 GB, and pages in use by the driver are wired.
 */
#define	mapping_gfp_mask(mapping)		((void)(mapping), (gfp_t)0)
#define	mapping_set_gfp_mask(mapping, mask)	((void)(mapping), (void)(mask))
#define	mapping_set_unevictable(mapping)	((void)(mapping))

/* The extra arguments are for a hardening check FreeBSD does not have. */
#define	kmem_cache_create_usercopy(name, size, align, flags, off, len, ctor) \
	kmem_cache_create((name), (size), (align), (flags), (ctor))

#undef regulator_enable
#undef regulator_disable
#undef devm_request_irq
#undef devm_free_irq
#undef synchronize_irq
#define	devm_request_irq(dev, irq, handler, flags, name, arg)		\
	lima_request_irq((dev), (irq), (handler), (name), (arg))
#define	devm_free_irq(dev, irq, arg)	lima_free_irq((dev), (irq), (arg))
#define	synchronize_irq(irq)		lima_synchronize_irq(irq)

#define	platform_get_irq_byname_optional(pdev, name)			\
	platform_get_irq_byname((pdev), (name))
#define	devm_platform_ioremap_resource(pdev, index)			\
	lima_ioremap_resource((pdev), (index))

#define	devm_clk_get(dev, id)		lima_clk_get((dev), (id))
#define	devm_reset_control_array_get_optional_shared(dev)		\
	lima_reset_get(dev)
#define	reset_control_assert(rstc)	lima_reset_assert(rstc)
#define	reset_control_deassert(rstc)	lima_reset_deassert(rstc)
#define	devm_regulator_get_optional(dev, id)				\
	lima_supply_get((dev), (id))
#define	regulator_enable(reg)		lima_supply_enable(reg)
#define	regulator_disable(reg)		lima_supply_disable(reg)

#define	dma_alloc_wc(dev, size, handle, flag)				\
	lima_dma_alloc_wc((dev), (size), (handle), (flag))
#define	sysfs_create_bin_file(kobj, attr)				\
	lima_sysfs_create_bin_file((kobj), (attr))
#define	sysfs_remove_bin_file(kobj, attr)				\
	lima_sysfs_remove_bin_file((kobj), (attr))
#define	drm_gem_shmem_mmap(shmem, vma)	lima_gem_shmem_mmap((shmem), (vma))
#endif /* !LIMA_COMPAT_IMPL */

#endif /* _LIMA_COMPAT_H_ */
