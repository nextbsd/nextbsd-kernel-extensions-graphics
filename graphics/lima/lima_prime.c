/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * CPU mappings of buffers that belong to the display device.
 *
 * With Mesa's kmsro every scanout buffer is allocated by the display driver
 * and imported here, and Mesa's lima maps such a buffer through the lima
 * device when the CPU has to touch it. On Linux drm_gem_shmem_mmap() forwards
 * that to dma_buf_mmap(), which LinuxKPI does not have, so the shared helper
 * answers -ENODEV. This does what dma_buf_mmap() does: hand the mapping to the
 * exporter.
 */

#include <linux/dma-buf.h>
#include <linux/mm.h>

#include <drm/drm_gem.h>
#include <drm/drm_gem_shmem_helper.h>

int
lima_gem_shmem_mmap(struct drm_gem_shmem_object *shmem,
    struct vm_area_struct *vma)
{
	struct drm_gem_object *obj = &shmem->base;
	struct dma_buf *dma_buf;
	int ret;

	if (obj->import_attach == NULL) {
		return (drm_gem_shmem_mmap(shmem, vma));
	}

	dma_buf = obj->import_attach->dmabuf;
	if (dma_buf->ops->mmap == NULL ||
	    vma->vm_end - vma->vm_start > dma_buf->size) {
		return (-EINVAL);
	}

	/*
	 * The offset is lima's fake one, which means nothing to the exporter;
	 * it adds its own to an offset within the buffer.
	 */
	vma->vm_pgoff = 0;
	vma->vm_private_data = NULL;
	vma->vm_ops = NULL;

	ret = dma_buf->ops->mmap(dma_buf, vma);
	if (ret == 0) {
		/*
		 * The mapping now holds the exporter's object, so the
		 * reference drm_gem_mmap_obj() took on ours has no owner.
		 */
		drm_gem_object_put(obj);
	}
	return (ret);
}
