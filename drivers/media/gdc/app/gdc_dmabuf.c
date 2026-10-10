// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/platform_device.h>
#include <linux/mm_types.h>
#include <linux/mutex.h>
#include <linux/dma-buf.h>
#include <linux/scatterlist.h>
#include <linux/pagemap.h>
#include <linux/dma-mapping.h>
#include <api/gdc_api.h>
#include <linux/dma-map-ops.h>
#include <linux/cma.h>
#include <linux/kasan.h>
#include <linux/iosys-map.h>
#include <linux/vmalloc.h>

#include "system_log.h"
#include "gdc_dmabuf.h"

static void clear_dma_buffer(struct aml_dma_buffer *buffer, int index);

static void *aml_mm_vmap(phys_addr_t phys, unsigned long size)
{
	u32 offset, npages;
	struct page **pages = NULL;
	pgprot_t pgprot = PAGE_KERNEL;
	void *vaddr;
	int i;

	offset = offset_in_page(phys);
	npages = DIV_ROUND_UP(size + offset, PAGE_SIZE);

	pages = vmalloc(sizeof(struct page *) * npages);
	if (!pages)
		return NULL;
	for (i = 0; i < npages; i++) {
		pages[i] = phys_to_page(phys);
		phys += PAGE_SIZE;
	}
	/* pgprot = pgprot_writecombine(PAGE_KERNEL); */

	vaddr = vmap(pages, npages, VM_MAP, pgprot);
	if (!vaddr) {
		vfree(pages);
		return NULL;
	}
	vfree(pages);
	pr_debug("[HIGH-MEM-MAP] pa(%lx) to va(%p), size: %d\n",
		(unsigned long)phys, vaddr, npages << PAGE_SHIFT);
	return vaddr;
}

static void *aml_map_phyaddr_to_virt(dma_addr_t phys, unsigned long size)
{
	void *vaddr = NULL;

	if (!PageHighMem(phys_to_page(phys)))
		return phys_to_virt(phys);
	vaddr = aml_mm_vmap(phys, size);
	return vaddr;
}

/* refer to is_vmalloc_addr() and is_vmalloc_or_module_addr() */
#ifdef CONFIG_MMU
int _is_vmalloc_or_module_addr(const void *x)
{
	/*
	 * ARM, x86-64 and sparc64 put modules in a special place,
	 * and fall back on vmalloc() if that fails. Others
	 * just put it in the vmalloc space.
	 */
	unsigned long addr = (unsigned long)x;

#if defined(CONFIG_MODULES) && defined(MODULES_VADDR)
	if (addr >= MODULES_VADDR && addr < MODULES_END)
		return 1;
#endif

	return addr >= VMALLOC_START && addr < VMALLOC_END;
}
#else
static inline int _is_vmalloc_or_module_addr(const void *x)
{
	return 0;
}
#endif

/* dma free*/
static void aml_dma_put(void *buf_priv)
{
	struct aml_dma_buf *buf = buf_priv;
	struct page *cma_pages = NULL;
	struct cma *cma_area;
	void *vaddr = (void *)(PAGE_MASK & (ulong)buf->vaddr);

	if (!atomic_dec_and_test(&buf->refcount)) {
		pr_debug("aml_dma_buf=0x%p, refcount=%d\n",
			buf, atomic_read(&buf->refcount));
		return;
	} else {
		pr_debug("aml_dma_buf=0x%p, refcount=%d\n",
			buf, atomic_read(&buf->refcount));
	}
	cma_pages = phys_to_page(buf->dma_addr);
	if (_is_vmalloc_or_module_addr(vaddr))
		vunmap(vaddr);
	/* change in kernel5.15 */
	if (buf->dev && buf->dev->cma_area)
		cma_area = buf->dev->cma_area;
	else
		cma_area = dma_contiguous_default_area;
	if (!cma_release(cma_area, cma_pages, buf->size >> PAGE_SHIFT))
		pr_err("failed to release cma buffer\n");

	buf->vaddr = NULL;
	if (buf->index < AML_MAX_DMABUF && buf->priv)
		clear_dma_buffer((struct aml_dma_buffer *)buf->priv,
				 buf->index);
	put_device(buf->dev);

	gdc_log(LOG_DEBUG, "gdc free:aml_dma_buf=0x%p,buf->index=%d\n",
		buf, buf->index);
	kfree(buf);
}

static void *aml_dma_alloc(struct device *dev, unsigned long attrs,
			   unsigned long size, enum dma_data_direction dma_dir,
			   gfp_t gfp_flags)
{
	struct aml_dma_buf *buf;
	struct page *cma_pages = NULL;
	dma_addr_t paddr = 0;
	struct cma *cma_area;

	if (WARN_ON(!dev))
		return (void *)(-EINVAL);

	buf = kzalloc(sizeof(*buf), GFP_KERNEL);
	if (!buf)
		return NULL;

	if (attrs)
		buf->attrs = attrs;

	/* change in kernel5.15 */
	if (dev && dev->cma_area)
		cma_area = dev->cma_area;
	else
		cma_area = dma_contiguous_default_area;

	cma_pages = cma_alloc(cma_area, size >> PAGE_SHIFT, 0, GFP_KERNEL);
	if (cma_pages) {
		paddr = page_to_phys(cma_pages);
	} else {
		kfree(buf);
		return NULL;
	}
	buf->vaddr = aml_map_phyaddr_to_virt(paddr, size);
	buf->dev = get_device(dev);
	buf->size = size;
	buf->dma_dir = dma_dir;
	buf->dma_addr = paddr;
	atomic_inc(&buf->refcount);
	gdc_log(LOG_DEBUG, "aml_dma_buf=0x%p, refcount=%d\n",
		buf, atomic_read(&buf->refcount));

	return buf;
}

static int aml_dma_mmap(void *buf_priv, struct vm_area_struct *vma)
{
	struct aml_dma_buf *buf = buf_priv;
	unsigned long pfn = 0;
	unsigned long vsize;
	int ret;

	if (!buf || !vma)
		return -EINVAL;

	vsize = vma->vm_end - vma->vm_start;

	pfn = buf->dma_addr >> PAGE_SHIFT;
	ret = remap_pfn_range(vma, vma->vm_start, pfn,
			      vsize, vma->vm_page_prot);
	if (ret)
		return ret;
	vm_flags_set(vma, VM_DONTEXPAND);

	gdc_log(LOG_DEBUG, "mapped dma addr 0x%08lx at 0x%08lx, size %d\n",
		(unsigned long)buf->dma_addr, vma->vm_start,
		buf->size);
	return 0;
}

/*********************************************/
/*         DMABUF ops for exporters          */
/*********************************************/
struct aml_attachment {
	struct sg_table sgt;
	enum dma_data_direction dma_dir;
};

static int aml_dmabuf_ops_attach(struct dma_buf *dbuf,
				 struct dma_buf_attachment *dbuf_attach)
{
	struct aml_attachment *attach;
	struct aml_dma_buf_priv *buf_priv = dbuf->priv;
	struct aml_dma_buf *buf = buf_priv->aml_buf;
	// coverity[dereference:SUPPRESS] aml_buf set by exporter
	int num_pages = PAGE_ALIGN(buf->size) / PAGE_SIZE;
	struct sg_table *sgt;
	struct scatterlist *sg;
	phys_addr_t phys = buf->dma_addr;
	unsigned int i;
	int ret;

	attach = kzalloc(sizeof(*attach), GFP_KERNEL);
	if (!attach)
		return -ENOMEM;

	sgt = &attach->sgt;
	/* Copy the buf->base_sgt scatter list to the attachment, as we can't
	 * map the same scatter list to multiple attachments at the same time.
	 */
	ret = sg_alloc_table(sgt, num_pages, GFP_KERNEL);
	if (ret) {
		kfree(attach);
		return -ENOMEM;
	}
	// coverity[null_field:SUPPRESS] sgl valid after successful sg_alloc_table
	for_each_sg(sgt->sgl, sg, sgt->nents, i) {
		struct page *page = phys_to_page(phys);

		sg_set_page(sg, page, PAGE_SIZE, 0);
		phys += PAGE_SIZE;
	}

	attach->dma_dir = DMA_NONE;
	dbuf_attach->priv = attach;

	return 0;
}

static void aml_dmabuf_ops_detach(struct dma_buf *dbuf,
				  struct dma_buf_attachment *db_attach)
{
	struct aml_attachment *attach = db_attach->priv;
	struct sg_table *sgt;

	if (!attach)
		return;

	sgt = &attach->sgt;

	/* release the scatterlist cache */
	if (attach->dma_dir != DMA_NONE)
		dma_unmap_sg(db_attach->dev, sgt->sgl, sgt->orig_nents,
			     attach->dma_dir);
	sg_free_table(sgt);
	kfree(attach);
	db_attach->priv = NULL;
}

static struct sg_table *aml_dmabuf_ops_map(struct dma_buf_attachment *db_attach,
					   enum dma_data_direction dma_dir)
{
	struct aml_attachment *attach = db_attach->priv;
	/* stealing dmabuf mutex to serialize map/unmap operations */
	struct sg_table *sgt;

	// coverity[dereference:SUPPRESS] attach from dma-buf core
	sgt = &attach->sgt;
	/* return previously mapped sg table */
	if (attach->dma_dir == dma_dir) {
		return sgt;
	}

	/* release any previous cache */
	if (attach->dma_dir != DMA_NONE) {
		dma_unmap_sg(db_attach->dev, sgt->sgl, sgt->orig_nents,
			     attach->dma_dir);
		attach->dma_dir = DMA_NONE;
	}

	/* mapping to the client with new direction */
	sgt->nents = dma_map_sg(db_attach->dev, sgt->sgl, sgt->orig_nents,
				dma_dir);
	if (!sgt->nents) {
		return (void *)(-EIO);
	}

	attach->dma_dir = dma_dir;

	return sgt;
}

static void aml_dmabuf_ops_unmap(struct dma_buf_attachment *db_attach,
				 struct sg_table *sgt,
				 enum dma_data_direction dma_dir)
{
	/* nothing to be done here */
}

static void aml_dmabuf_ops_release(struct dma_buf *dbuf)
{
	struct aml_dma_buf_priv *buf_priv = dbuf->priv;
	struct aml_dma_buf *buf = buf_priv->aml_buf;

	if (buf_priv->alloc && buf)
		aml_dma_put(buf);
}

static int aml_dmabuf_ops_vmap(struct dma_buf *dbuf, struct iosys_map *map)
{
	struct aml_dma_buf_priv *buf_priv = dbuf->priv;
	struct aml_dma_buf *buf = buf_priv->aml_buf;

	// coverity[dereference:SUPPRESS] aml_buf set by exporter
	iosys_map_set_vaddr(map, buf->vaddr);
	return 0;
}

static int aml_dmabuf_ops_mmap(struct dma_buf *dbuf,
			       struct vm_area_struct *vma)
{
	struct aml_dma_buf_priv *buf_priv = dbuf->priv;
	struct aml_dma_buf *buf = buf_priv->aml_buf;

	return aml_dma_mmap(buf, vma);
}

static struct dma_buf_ops gdc_dmabuf_ops = {
	.attach = aml_dmabuf_ops_attach,
	.detach = aml_dmabuf_ops_detach,
	.map_dma_buf = aml_dmabuf_ops_map,
	.unmap_dma_buf = aml_dmabuf_ops_unmap,
	.vmap = aml_dmabuf_ops_vmap,
	.mmap = aml_dmabuf_ops_mmap,
	.release = aml_dmabuf_ops_release,
};

static struct dma_buf *get_dmabuf(struct aml_dma_buf_priv *buf_priv,
				  unsigned long flags)
{
	struct aml_dma_buf *buf;
	struct dma_buf *dbuf;
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	int ret = 0;

	if (!buf_priv || !buf_priv->aml_buf) {
		ret = -1;
		goto error;
	}

	buf = buf_priv->aml_buf;
	if (WARN_ON(!buf->vaddr) || buf->size == 0) {
		ret = -2;
		goto error;
	}

	exp_info.ops = &gdc_dmabuf_ops;
	exp_info.size = buf->size;
	exp_info.flags = flags;
	exp_info.priv = buf_priv;
	exp_info.exp_name = "gdc";

	if (WARN_ON(!buf->vaddr)) {
		ret = -3;
		goto error;
	}

	dbuf = dma_buf_export(&exp_info);
	if (IS_ERR(dbuf)) {
		ret = -4;
		goto error;
	}

	/* dmabuf keeps reference to vb2 buffer */
	atomic_inc(&buf->refcount);
	gdc_log(LOG_DEBUG, "get_dmabuf, aml_dma_buf=0x%p, refcount=%d\n",
		buf, atomic_read(&buf->refcount));

	return dbuf;
error:
	gdc_log(LOG_ERR, "get_dmabuf fail! ret:%d\n", ret);
	return NULL;
}

/* ge2d dma-buf api.h*/
static int find_empty_dma_buffer(struct aml_dma_buffer *buffer)
{
	int i;
	int found = 0;

	for (i = 0; i < AML_MAX_DMABUF; i++) {
		if (!buffer->gd_buffer[i].alloc) {
			gdc_log(LOG_DEBUG, "find_empty_dma_buffer: i=%d\n", i);
			found = 1;
			break;
		}
	}
	if (found)
		return i;
	else
		return -1;
}

static void clear_dma_buffer(struct aml_dma_buffer *buffer, int index)
{
	mutex_lock(&buffer->lock);
	buffer->gd_buffer[index].aml_buf = NULL;
	buffer->gd_buffer[index].index = 0;
	buffer->gd_buffer[index].alloc = 0;
	mutex_unlock(&buffer->lock);
}

void *gdc_dma_buffer_create(void)
{
	int i;
	struct aml_dma_buffer *buffer;

	buffer = kzalloc(sizeof(*buffer), GFP_KERNEL);
	if (!buffer)
		return NULL;

	mutex_init(&buffer->lock);
	for (i = 0; i < AML_MAX_DMABUF; i++) {
		buffer->gd_buffer[i].aml_buf = NULL;
		buffer->gd_buffer[i].index = 0;
		buffer->gd_buffer[i].alloc = 0;
	}
	return buffer;
}

void gdc_dma_buffer_destroy(struct aml_dma_buffer *buffer)
{
	kfree(buffer);
}

int gdc_dma_buffer_alloc(struct aml_dma_buffer *buffer,
			 struct device *dev,
			 struct gdc_dmabuf_req_s *gdc_req_buf)
{
	void *buf;
	struct aml_dma_buf *dma_buf;
	unsigned int size;
	int index;

	if (WARN_ON(!dev))
		return (-EINVAL);
	if (!gdc_req_buf)
		return (-EINVAL);
	if (!buffer)
		return (-EINVAL);

	size = PAGE_ALIGN(gdc_req_buf->len);
	if (size == 0)
		return (-EINVAL);
	buf = aml_dma_alloc(dev, 0, size, gdc_req_buf->dma_dir,
			    GFP_HIGHUSER | __GFP_ZERO);
	if (!buf)
		return (-ENOMEM);
	mutex_lock(&buffer->lock);
	index = find_empty_dma_buffer(buffer);
	if (index < 0 || index >= AML_MAX_DMABUF) {
		pr_err("no empty buffer found\n");
		mutex_unlock(&buffer->lock);
		aml_dma_put(buf);
		return (-ENOMEM);
	}
	((struct aml_dma_buf *)buf)->priv = buffer;
	((struct aml_dma_buf *)buf)->index = index;
	buffer->gd_buffer[index].aml_buf = buf;
	buffer->gd_buffer[index].index = index;
	buffer->gd_buffer[index].alloc = 1;
	mutex_unlock(&buffer->lock);
	gdc_req_buf->index = index;
	dma_buf = (struct aml_dma_buf *)buf;
	if (dma_buf->dma_dir == DMA_FROM_DEVICE)
		// coverity[dereference:SUPPRESS] dev set at export
		dma_sync_single_for_cpu(dma_buf->dev,
					dma_buf->dma_addr,
					dma_buf->size, DMA_FROM_DEVICE);
	return 0;
}

int gdc_dma_buffer_free(struct aml_dma_buffer *buffer, int index)
{
	struct aml_dma_buf *buf;

	if (!buffer)
		return (-EINVAL);
	if (index < 0 || index >= AML_MAX_DMABUF)
		return (-EINVAL);

	buf = buffer->gd_buffer[index].aml_buf;
	if (!buf) {
		pr_err("aml_dma_buf is null\n");
		return (-EINVAL);
	}
	aml_dma_put(buf);
	return 0;
}

int gdc_dma_buffer_export(struct aml_dma_buffer *buffer,
			  struct gdc_dmabuf_exp_s *gdc_exp_buf)
{
	struct aml_dma_buf_priv *buf;
	struct dma_buf *dbuf;
	int ret, index;
	unsigned int flags;

	if (!gdc_exp_buf) {
		ret = -1;
		goto error;
	}
	if (!buffer) {
		ret = -2;
		goto error;
	}

	index = gdc_exp_buf->index;
	if (index < 0 || index >= AML_MAX_DMABUF) {
		ret = -3;
		goto error;
	}

	flags = gdc_exp_buf->flags;
	buf = &buffer->gd_buffer[index];
	if (!buf) {
		ret = -4;
		goto error;
	}
	dbuf = get_dmabuf(buf, flags & O_ACCMODE);
	if (IS_ERR_OR_NULL(dbuf)) {
		ret = -5;
		goto error;
	}
	ret = dma_buf_fd(dbuf, flags & ~O_ACCMODE);
	if (ret < 0) {
		ret = -6;
		dma_buf_put(dbuf);
		goto error;
	}
	gdc_log(LOG_DEBUG,
		"buffer %d,exported as %d descriptor, aml_dma_buf(buf)=0x%p, dmabuf=0x%p\n",
		index, ret, buf, dbuf);
	buffer->gd_buffer[index].fd = ret;
	buffer->gd_buffer[index].dbuf = dbuf;
	gdc_exp_buf->fd = ret;
	return 0;
error:
	gdc_log(LOG_ERR, "gdc_dma_buffer_export fail! ret:%d\n", ret);
	return (-EINVAL);
}

int gdc_dma_buffer_map(struct aml_dma_cfg *cfg)
{
	int fd;
	struct dma_buf *dbuf = NULL;
	struct dma_buf_attachment *d_att = NULL;
	struct sg_table *sg = NULL;
	struct device *dev = NULL;
	enum dma_data_direction dir;
	int ret = 0;

	if (!cfg || cfg->fd < 0 || !cfg->dev) {
		ret = -1;
		goto error;
	}
	fd = cfg->fd;
	dev = cfg->dev;
	dir = cfg->dir;
	dbuf = dma_buf_get(fd);
	if (IS_ERR(dbuf)) {
		ret = -2;
		goto error;
	}
	d_att = dma_buf_attach(dbuf, dev);
	if (IS_ERR(d_att)) {
		ret = -3;
		goto attach_err;
	}

	sg = dma_buf_map_attachment(d_att, dir);
	if (IS_ERR(sg)) {
		ret = -4;
		goto map_attach_err;
	}

	cfg->dbuf = dbuf;
	cfg->attach = d_att;
	cfg->sg = sg;
	gdc_log(LOG_DEBUG, "dbuf map=0x%p\n", dbuf);

	return 0;

map_attach_err:
	dma_buf_detach(dbuf, d_att);

attach_err:
	dma_buf_put(dbuf);

error:
	gdc_log(LOG_ERR, "gdc_dma_buffer_map fail! ret:%d\n", ret);
	return -1;
}

static int gdc_dma_buffer_get_phys_internal(struct aml_dma_buffer *buffer,
					    struct aml_dma_cfg *cfg,
					    dma_addr_t *addr)
{
	int i = 0, ret = -1;
	struct aml_dma_buf *dma_buf;
	struct dma_buf *dbuf = NULL;

	for (i = 0; i < AML_MAX_DMABUF; i++) {
		if (buffer->gd_buffer[i].alloc) {
			dbuf = dma_buf_get(cfg->fd);
			if (IS_ERR(dbuf)) {
				pr_err("failed to get dma buffer,fd=%d, dbuf=%p\n",
				       cfg->fd, dbuf);
				return -EINVAL;
			}
			dma_buf_put(dbuf);
			if (dbuf == buffer->gd_buffer[i].dbuf) {
				cfg->dbuf = dbuf;
				dma_buf = buffer->gd_buffer[i].aml_buf;
				// coverity[dereference:SUPPRESS] aml_buf set by exporter
				*addr = dma_buf->dma_addr;
				ret = 0;
				break;
			}
		}
	}
	return ret;
}

int gdc_dma_buffer_get_phys(struct aml_dma_buffer *buffer,
			    struct aml_dma_cfg *cfg, dma_addr_t *addr)
{
	struct sg_table *sg_table;
	int ret = 0;

	if (!cfg || cfg->fd < 0) {
		ret = -1;
		goto error;
	}
	ret = gdc_dma_buffer_get_phys_internal(buffer, cfg, addr);
	if (ret < 0) {
		gdc_log(LOG_DEBUG, "get_phys(fd=%d) is external.\n", cfg->fd);
		ret = gdc_dma_buffer_map(cfg);
		if (ret < 0) {
			ret = -2;
			goto error;
		}
		if (cfg->sg) {
			sg_table = cfg->sg;
			// coverity[null_field:SUPPRESS] sgl valid after successful map
			*addr = sg_dma_address(sg_table->sgl);
			ret = 0;
		}
		gdc_dma_buffer_unmap(cfg);
	}
	return ret;
error:
	gdc_log(LOG_ERR, "gdc_dma_buffer_get_phys fail! ret:%d\n", ret);
	return -1;
}

void gdc_dma_buffer_unmap(struct aml_dma_cfg *cfg)
{
	int fd = -1;
	struct dma_buf *dbuf = NULL;
	struct dma_buf_attachment *d_att = NULL;
	struct sg_table *sg = NULL;
	struct device *dev = NULL;
	enum dma_data_direction dir;

	if (!cfg || cfg->fd < 0 || !cfg->dev ||
	    !cfg->dbuf || !cfg->attach ||
	    !cfg->sg) {
		pr_err("error input param\n");
		return;
	}

	fd = cfg->fd;
	dev = cfg->dev;
	dir = cfg->dir;
	dbuf = cfg->dbuf;
	d_att = cfg->attach;
	sg = cfg->sg;

	dma_buf_unmap_attachment(d_att, sg, dir);

	dma_buf_detach(dbuf, d_att);

	dma_buf_put(dbuf);
	gdc_log(LOG_DEBUG, "dbuf unmap=0x%p\n", dbuf);
}

static bool is_module_dmabuf(struct dma_buf *dmabuf)
{
	bool ret = false;

	if (dmabuf->ops && dmabuf->ops == &gdc_dmabuf_ops)
		ret = true;

	return ret;
}

void gdc_dma_buffer_dma_flush(struct device *dev, int fd)
{
	struct dma_buf *dmabuf;
	struct aml_dma_buf_priv *buf_priv;
	struct aml_dma_buf *buf;
	int ret = 0;

	dmabuf = dma_buf_get(fd);
	if (IS_ERR(dmabuf)) {
		ret = -1;
		goto error;
	}
	if (!is_module_dmabuf(dmabuf)) {
		gdc_log(LOG_DEBUG, "dma flush, dmabuf=0x%p is not allocated by this module\n",
			dmabuf);
		goto put;
	}

	buf_priv = dmabuf->priv;
	buf = buf_priv->aml_buf;
	if (!buf) {
		ret = -2;
		goto error;
	}
	if (buf->size > 0 && buf->dev == dev)
		// coverity[dereference:SUPPRESS] dev set at alloc
		dma_sync_single_for_device(buf->dev, buf->dma_addr,
					   buf->size, DMA_TO_DEVICE);
put:
	dma_buf_put(dmabuf);
	return;

error:
	gdc_log(LOG_ERR, "gdc_dma_buffer_dma_flush fail! ret: %d\n", ret);
	return;
}

void gdc_dma_buffer_cache_flush(struct device *dev, int fd)
{
	struct dma_buf *dmabuf;
	struct aml_dma_buf_priv *buf_priv;
	struct aml_dma_buf *buf;
	int ret = 0;

	dmabuf = dma_buf_get(fd);
	if (IS_ERR(dmabuf)) {
		ret = -1;
		goto error;
	}
	if (!is_module_dmabuf(dmabuf)) {
		gdc_log(LOG_DEBUG, "cache_flush, dmabuf=0x%p is not allocated by this module\n",
			dmabuf);
		goto put;
	}

	buf_priv = dmabuf->priv;
	buf = buf_priv->aml_buf;
	if (!buf) {
		ret = -2;
		goto error;
	}
	if (buf->size > 0 && buf->dev == dev)
		// coverity[dereference:SUPPRESS] dev set at alloc
		dma_sync_single_for_cpu(buf->dev, buf->dma_addr,
					buf->size, DMA_FROM_DEVICE);
put:
	dma_buf_put(dmabuf);
	return;

error:
	gdc_log(LOG_ERR, "gdc_dma_buffer_cache_flush fail! ret: %d\n", ret);
	return;
}
