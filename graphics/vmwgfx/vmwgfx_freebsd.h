/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * LinuxKPI supplements for the vendored vmwgfx driver (nextbsd/nextbsd#842).
 *
 * Included from vmwgfx_drv.h under #ifdef __FreeBSD__, after that file's own
 * includes, so every TU of the driver sees it. It holds the things that belong
 * to headers LinuxKPI DOES ship (linux/mm.h, linux/io.h, linux/idr.h, ...) but
 * that those headers lack: a same-named header under graphics/include/ could
 * never be found, because the LinuxKPI one wins the include search. Headers
 * LinuxKPI does not ship at all live in graphics/include/ instead.
 *
 * Everything here is a candidate for LinuxKPI proper; each entry says what the
 * real thing is.
 */
#ifndef _VMWGFX_FREEBSD_H_
#define	_VMWGFX_FREEBSD_H_

#include <sys/param.h>
#include <sys/systm.h>

#include <linux/device.h>
#include <linux/err.h>
#include <linux/idr.h>
#include <linux/io.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/types.h>

struct dma_buf;

/*
 * <linux/version.h>: Linux generates LINUX_VERSION_MAJOR/PATCHLEVEL/SUBLEVEL
 * next to LINUX_VERSION_CODE. The driver reports them to the host in
 * SVGA_REG_GUEST_DRIVER_VERSION1. Derived from the LinuxKPI level the module
 * is built for (61200 -> 6.12.0) rather than hard-coded.
 */
#ifndef LINUX_VERSION_MAJOR
#define	LINUX_VERSION_MAJOR		(LINUXKPI_VERSION / 10000)
#define	LINUX_VERSION_PATCHLEVEL	((LINUXKPI_VERSION / 100) % 100)
#define	LINUX_VERSION_SUBLEVEL		(LINUXKPI_VERSION % 100)
#endif

/*
 * <linux/pci_ids.h>: LinuxKPI's table has no VMware entry.
 */
#ifndef PCI_VENDOR_ID_VMWARE
#define	PCI_VENDOR_ID_VMWARE	0x15ad
#endif

/*
 * <linux/list.h>: LinuxKPI spells the initialiser LINUX_LIST_HEAD_INIT (and
 * provides LIST_HEAD() itself), to stay clear of <sys/queue.h>.
 * vmwgfx_validation.h's DECLARE_VAL_CONTEXT uses the Linux name.
 */
#ifndef LIST_HEAD_INIT
#define	LIST_HEAD_INIT(name)	LINUX_LIST_HEAD_INIT(name)
#endif

/*
 * <linux/mm.h>: VM_RAND_READ is the madvise(MADV_RANDOM) hint; the fault
 * handler uses it only to decide how many pages to prefault. LinuxKPI's vma
 * never carries it.
 */
#ifndef VM_RAND_READ
#define	VM_RAND_READ	0
#endif

/*
 * <linux/idr.h>: idr_init_base() sets the lowest id the idr hands out. The
 * driver passes base 1 and ALSO passes an explicit start of 1 to every
 * idr_alloc() on those idrs, so the base is an optimisation hint only.
 */
#ifndef idr_init_base
#define	idr_init_base(idr, base)	idr_init(idr)
#endif

/*
 * <linux/io.h>: devm_memremap(). LinuxKPI has memremap() and
 * devm_add_action(); this is the two put together. Used once, for the SVGA II
 * FIFO BAR.
 */
static inline void
vmw_fbsd_memunmap_action(void *addr)
{
	memunmap(addr);
}

static inline void *
vmw_fbsd_devm_memremap(struct device *dev, resource_size_t offset, size_t size,
    unsigned long flags)
{
	void *addr;

	addr = memremap(offset, size, flags);
	if (addr == NULL)
		return (ERR_PTR(-ENOMEM));
	/*
	 * lkpi_devm_add_action() by name: LinuxKPI's devm_add_action() macro
	 * ends in a stray ';' and so cannot be used in an expression.
	 */
	if (lkpi_devm_add_action(dev, vmw_fbsd_memunmap_action, addr) != 0) {
		memunmap(addr);
		return (ERR_PTR(-ENOMEM));
	}
	return (addr);
}
#ifndef devm_memremap
#define	devm_memremap(dev, offset, size, flags)	\
	vmw_fbsd_devm_memremap(dev, offset, size, flags)
#endif

/*
 * <linux/io.h>: devm_ioremap(). LinuxKPI declares it as an inline that
 * returns NULL unconditionally, so on SVGA3 (arm64, registers in a memory
 * BAR) attach failed with "Failed mapping registers mmio memory". Seen on a
 * VirtualBox arm64 guest. <linux/io.h> is included first so the macro below
 * lands after LinuxKPI's own definition instead of rewriting it.
 */
#include <linux/io.h>

static inline void
vmw_fbsd_iounmap_action(void *addr)
{
	iounmap(addr);
}

static inline void *
vmw_fbsd_devm_ioremap(struct device *dev, resource_size_t offset,
    resource_size_t size)
{
	void *addr;

	addr = ioremap(offset, size);
	if (addr == NULL)
		return (NULL);
	if (lkpi_devm_add_action(dev, vmw_fbsd_iounmap_action, addr) != 0) {
		iounmap(addr);
		return (NULL);
	}
	return (addr);
}
#undef devm_ioremap
#define	devm_ioremap(dev, offset, size)	\
	vmw_fbsd_devm_ioremap(dev, offset, size)

/*
 * <linux/dmapool.h>: dma_pool_zalloc(). LinuxKPI passes __GFP_ZERO (M_ZERO)
 * straight to uma_zalloc_arg() on the pool's cache zone, and UMA then zeroes
 * the pool's own bookkeeping object -- the buffer address and DMA handle the
 * constructor has just filled in -- instead of the buffer. The call returns
 * NULL with a stale entry for DMA address 0 left in the pool's trie, and the
 * next call panics: "pctrie_insert_lookup_strict: key 0 is already present".
 * Seen at vmw_cmdbuf_man_create() on a VirtualBox arm64 guest. Allocate
 * without the flag and zero the buffer here; the caller passes the entry size
 * because struct dma_pool is opaque.
 */
#include <linux/dmapool.h>

static inline void *
vmw_fbsd_dma_pool_zalloc(struct dma_pool *pool, size_t size, gfp_t flags,
    dma_addr_t *handle)
{
	void *p;

	p = dma_pool_alloc(pool, flags & ~__GFP_ZERO, handle);
	if (p != NULL)
		memset(p, 0, size);
	return (p);
}

/*
 * <linux/dma-mapping.h>: LinuxKPI's dma_set_max_seg_size() is a no-op that
 * returns success and there is no getter. The driver sets U32_MAX at load and
 * reads it back once, to size scatterlist segments; answer with what it set.
 */
#ifndef dma_get_max_seg_size
/*
 * Rounded down to a page: LinuxKPI's __sg_alloc_table_from_pages() returns
 * -EINVAL for a max_segment that is not page-aligned (Linux rounds it down
 * itself), which failed every vmw_ttm_map_dma() -- "Unable to initialize
 * guest Memory OBjects" at attach.
 */
#define	dma_get_max_seg_size(dev)	\
	((unsigned int)(UINT_MAX & ~((unsigned int)PAGE_SIZE - 1)))
#endif

/*
 * <linux/dma-buf.h>: dma_buf_mmap() maps an IMPORTED dma-buf through its
 * exporter. drm-kmod's dma-buf has no such entry point. Only reached when
 * userspace mmaps a GEM handle that came from another device, which a
 * single-GPU guest never does.
 */
static inline int
vmw_fbsd_dma_buf_mmap(struct dma_buf *dmabuf __unused,
    struct vm_area_struct *vma __unused, unsigned long pgoff __unused)
{
	return (-ENODEV);
}
#ifndef dma_buf_mmap
#define	dma_buf_mmap(dmabuf, vma, pgoff)	\
	vmw_fbsd_dma_buf_mmap(dmabuf, vma, pgoff)
#endif

/*
 * <asm/io.h>: inl()/outl(). On x86 LinuxKPI maps them to <machine/cpufunc.h>
 * (and swaps outl's arguments to Linux order). arm64 has no port I/O and
 * LinuxKPI defines neither, but vmw_read()/vmw_write() are one inline function
 * with both the SVGA3 MMIO branch and the SVGA II port branch in it. On arm64
 * only SVGA3 (15ad:0406) is supported -- vmwgfx_supported() says so upstream
 * -- so the port branch is dead code there and only has to compile.
 */
#if !defined(__i386__) && !defined(__amd64__)
static inline u32
vmw_fbsd_no_inl(unsigned long port __unused)
{
	return (0);
}

static inline void
vmw_fbsd_no_outl(u32 value __unused, unsigned long port __unused)
{
}
#define	inl(port)		vmw_fbsd_no_inl(port)
#define	outl(value, port)	vmw_fbsd_no_outl(value, port)
#endif

#endif /* _VMWGFX_FREEBSD_H_ */
