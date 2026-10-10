// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2021 Amlogic, Inc. All rights reserved.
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
#include <linux/dma-map-ops.h>
#include <linux/cma.h>
#include <linux/kasan.h>
#include <linux/iosys-map.h>
#include <linux/vmalloc.h>

#include "ge2d_log.h"
#include "ge2d_dmabuf.h"

ktime_t time_sync_cache_start;
ktime_t time_sync_cache_end;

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

/* change in kernel5.15 */
static int aml_is_vmalloc_or_module_addr(const void *x)
{
#if defined(CONFIG_MODULES) && defined(MODULES_VADDR)
	unsigned long addr = (unsigned long)kasan_reset_tag(x);
	if (addr >= MODULES_VADDR && addr < MODULES_END)
		return 1;
#endif
	return is_vmalloc_addr(x);
}

/* dma free*/
static void aml_dma_put(void *buf_priv)
{
	struct aml_dma_buf *buf = buf_priv;
	struct page *cma_pages = NULL;
	void *vaddr = (void *)(PAGE_MASK & (ulong)buf->vaddr);
	struct cma *cma_area;

	if (!atomic_dec_and_test(&buf->refcount)) {
		pr_debug("%s, aml_dma_buf=0x%p, refcount=%d\n",
			     __func__, buf, atomic_read(&buf->refcount));
		return;
	} else {
		pr_debug("%s, aml_dma_buf=0x%p, refcount=%d\n",
			     __func__, buf, atomic_read(&buf->refcount));
	}

	cma_pages = phys_to_page(buf->dma_addr);
	if (aml_is_vmalloc_or_module_addr(vaddr))
		vunmap(vaddr);

	/* change in kernel5.15 */
	if (buf->dev && buf->dev->cma_area)
		cma_area = buf->dev->cma_area;
	else
		cma_area = dma_contiguous_default_area;
	if (!cma_release(cma_area, cma_pages, buf->size >> PAGE_SHIFT)) {
		pr_err("failed to release cma buffer\n");
	}
	buf->vaddr = NULL;
	if (buf->index < AML_MAX_DMABUF && buf->priv)
		clear_dma_buffer((struct aml_dma_buffer *)buf->priv,
				 buf->index);
	put_device(buf->dev);
	ge2d_log_dbg("ge2d free:aml_dma_buf=0x%p,buf->index=%d\n",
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

	buf = kzalloc(sizeof(*buf), GFP_KERNEL | gfp_flags);
	if (!buf)
		return NULL;

	if (attrs)
		buf->attrs = attrs;
	/* change in kernel5.15 */
	if (dev && dev->cma_area)
		cma_area = dev->cma_area;
	else
		cma_area = dma_contiguous_default_area;
#if CONFIG_AMLOGIC_KERNEL_VERSION >= 14515
	cma_pages = cma_alloc(cma_area, size >> PAGE_SHIFT, 0, GFP_KERNEL);
#else
	cma_pages = cma_alloc(cma_area, size >> PAGE_SHIFT, 0, 0);
#endif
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
	ge2d_log_dbg("aml_dma_buf=0x%p, refcount=%d\n",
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
	ge2d_log_dbg("mapped dma addr 0x%08lx at 0x%08lx, size %d\n",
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
	/*coverity[null_field] aml_buf is set when dmabuf exported*/
	struct aml_dma_buf *buf = buf_priv->aml_buf;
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
		/*coverity[null_field] sgt->sgl is valid after sg_alloc_table*/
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
	/*coverity[null_field] priv is set by dma-buf framework on attach*/
	struct aml_attachment *attach = db_attach->priv;
	/* stealing dmabuf mutex to serialize map/unmap operations */
	struct sg_table *sgt;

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
	/*coverity[null_field] aml_buf is set when dmabuf exported*/
	struct aml_dma_buf *buf = buf_priv->aml_buf;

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

static struct dma_buf_ops ge2d_dmabuf_ops = {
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

	exp_info.ops = &ge2d_dmabuf_ops;
	exp_info.size = buf->size;
	exp_info.flags = flags;
	exp_info.priv = buf_priv;
	exp_info.exp_name = "ge2d";
	if (WARN_ON(!buf->vaddr)) {
		ret = -3;
		goto error;
	}

	dbuf = dma_buf_export(&exp_info);
	if (IS_ERR_OR_NULL(dbuf)) {
		ret = -4;
		goto error;
	}

	/* dmabuf keeps reference to vb2 buffer */
	atomic_inc(&buf->refcount);
	ge2d_log_dbg("get_dmabuf: aml_dma_buf=0x%p, refcount=%d\n",
		     buf, atomic_read(&buf->refcount));
	return dbuf;
error:
	ge2d_log_err("get_dmabuf fail! ret:%d\n", ret);
	return NULL;
}

/* ge2d dma-buf api.h*/
static int find_empty_dma_buffer(struct aml_dma_buffer *buffer)
{
	int i;
	int found = 0;

	for (i = 0; i < AML_MAX_DMABUF; i++) {
		if (buffer->gd_buffer[i].alloc)
			continue;
		ge2d_log_dbg("find_empty_dma_buffer i=%d\n", i);
		found = 1;
		break;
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

void *ge2d_dma_buffer_create(void)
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

void ge2d_dma_buffer_destroy(struct aml_dma_buffer *buffer)
{
	kfree(buffer);
}

int ge2d_dma_buffer_alloc(struct aml_dma_buffer *buffer,
			  struct device *dev,
			  struct ge2d_dmabuf_req_s *ge2d_req_buf)
{
	void *buf;
	struct aml_dma_buf *dma_buf;
	unsigned int size;
	int index;

	if (WARN_ON(!dev))
		return (-EINVAL);
	if (!ge2d_req_buf)
		return (-EINVAL);
	if (!buffer)
		return (-EINVAL);

	size = PAGE_ALIGN(ge2d_req_buf->len);
	if (size == 0)
		return (-EINVAL);
	buf = aml_dma_alloc(dev, 0, size, ge2d_req_buf->dma_dir,
			    GFP_HIGHUSER | __GFP_ZERO);
	if (!buf)
		return (-ENOMEM);
	mutex_lock(&buffer->lock);
	index = find_empty_dma_buffer(buffer);
	if (index < 0 || index >= AML_MAX_DMABUF) {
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
	ge2d_req_buf->index = index;
	dma_buf = (struct aml_dma_buf *)buf;
	if (dma_buf->dma_dir == DMA_FROM_DEVICE)
		/*coverity[null_field] dev is set in aml_dma_alloc*/
		dma_sync_single_for_cpu(dma_buf->dev,
					dma_buf->dma_addr,
					dma_buf->size, DMA_FROM_DEVICE);
	return 0;
}

int ge2d_dma_buffer_free(struct aml_dma_buffer *buffer, int index)
{
	struct aml_dma_buf *buf;

	if (!buffer)
		return (-EINVAL);
	if (index < 0 || index >= AML_MAX_DMABUF)
		return (-EINVAL);

	buf = buffer->gd_buffer[index].aml_buf;
	if (!buf) {
		return (-EINVAL);
	}
	aml_dma_put(buf);
	return 0;
}

int ge2d_dma_buffer_export(struct aml_dma_buffer *buffer,
			   struct ge2d_dmabuf_exp_s *ge2d_exp_buf)
{
	struct aml_dma_buf_priv *buf;
	struct dma_buf *dbuf;
	int ret, index;
	unsigned int flags;

	if (!ge2d_exp_buf) {
		ret = -1;
		goto error;
	}
	if (!buffer) {
		ret = -2;
		goto error;
	}

	index = ge2d_exp_buf->index;
	if (index < 0 || index >= AML_MAX_DMABUF) {
		ret = -3;
		goto error;
	}

	flags = ge2d_exp_buf->flags;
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

	ge2d_log_dbg("buffer %d,exported as %d descriptor, aml_dma_buf(buf)=0x%p, dmabuf=0x%p\n",
		     index, ret, buf, dbuf);
	buffer->gd_buffer[index].fd = ret;
	buffer->gd_buffer[index].dbuf = dbuf;
	ge2d_exp_buf->fd = ret;
	return 0;
error:
	ge2d_log_err("ge2d_dma_buffer_export fail! ret:%d\n", ret);
	return (-EINVAL);
}

int ge2d_dma_buffer_map(struct aml_dma_cfg *cfg)
{
	int fd;
	struct dma_buf *dbuf = NULL;
	struct dma_buf_attachment *d_att = NULL;
	struct sg_table *sg = NULL;
	struct device *dev = NULL;
	enum dma_data_direction dir;
	int ret = 0;

	time_sync_cache_start = ktime_get();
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

	time_sync_cache_end = ktime_get();
	cfg->dbuf = dbuf;
	cfg->attach = d_att;
	cfg->sg = sg;
	ge2d_log_dbg("dbuf map=0x%p\n", dbuf);
	if (ge2d_log_level) {
		ktime_t diff_time;
		int time_ms = 0;

		diff_time = ktime_sub(time_sync_cache_end, time_sync_cache_start);
		time_ms = ktime_to_ms(diff_time);
		ge2d_log_dbg("buffer_map: ge2d sync cache cost time %d ms\n", time_ms);
	}
	return 0;

map_attach_err:
	dma_buf_detach(dbuf, d_att);

attach_err:
	dma_buf_put(dbuf);

error:
	ge2d_log_err("ge2d_dma_buffer_map fail! ret:%d\n", ret);
	return -1;
}

/* GE2D is a physical-address DMA engine without an IOMMU: callers program
 * a single base address and the hardware reads/writes linearly from there.
 * A dma-buf backed by scattered pages (system / system-uncached heaps) must
 * therefore be rejected -- taking just the first segment's address would
 * make GE2D read from, or worse write over, unrelated physical memory.
 *
 * Returns the length in bytes of the physically-contiguous run that starts
 * at the first segment. The walk stops at the first discontinuity,
 * zero-length segment or arithmetic overflow, so the caller can verify the
 * contiguous run covers the whole buffer the hardware will access.
 */
static size_t ge2d_sg_contiguous_size(struct sg_table *sgt)
{
	struct scatterlist *sg;
	phys_addr_t expected;
	size_t size = 0;
	int i;

	if (!sgt || !sgt->sgl)
		return 0;

	expected = sg_phys(sgt->sgl);
	for_each_sg(sgt->sgl, sg, sgt->orig_nents, i) {
		/* zero-length segments are malformed */
		if (!sg->length)
			break;
		if (sg_phys(sg) != expected)
			break;
		/* guard phys_addr_t and size_t wrap-around */
		if (expected + sg->length < expected ||
		    sg->length > SIZE_MAX - size)
			break;
		expected += sg->length;
		size += sg->length;
	}
	return size;
}

static int ge2d_dma_buffer_get_phys_internal(struct aml_dma_buffer *buffer,
					     struct aml_dma_cfg *cfg,
					     unsigned long *addr)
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
				/*coverity[null_field] aml_buf set with alloc under lock*/
				dma_buf = buffer->gd_buffer[i].aml_buf;
				*addr = dma_buf->dma_addr;
				ret = 0;
				break;
			}
		}
	}
	return ret;
}

int ge2d_dma_buffer_get_phys(struct aml_dma_buffer *buffer,
			     struct aml_dma_cfg *cfg, unsigned long *addr)
{
	struct sg_table *sg_table;
	struct page *page;
	int ret = 0;

	if (!cfg || cfg->fd < 0) {
		ret = -1;
		goto error;
	}
	ret = ge2d_dma_buffer_get_phys_internal(buffer, cfg, addr);
	if (ret < 0) {
		ret = ge2d_dma_buffer_map(cfg);
		if (ret < 0) {
			ret = -2;
			goto error;
		}

		/* ge2d_dma_buffer_map() should provide both sg_table and dma_buf */
		if (!cfg->sg || !cfg->dbuf) {
			ge2d_log_err("invalid dma buffer mapping, sg=%p dbuf=%p\n",
				     cfg->sg, cfg->dbuf);
			ge2d_dma_buffer_unmap(cfg);
			ret = -EINVAL;
			goto error;
		}
		sg_table = cfg->sg;
		if (ge2d_sg_contiguous_size(sg_table) < cfg->dbuf->size) {
			ge2d_log_err("reject non-contiguous dmabuf for ge2d, fd=%d orig_nents=%d size=%zu\n",
				     cfg->fd, sg_table->orig_nents,
				     cfg->dbuf->size);
			ge2d_dma_buffer_unmap(cfg);
			ret = -EINVAL;
			goto error;
		}
		/*coverity[null_field] sgt->sgl is valid after sg_alloc_table*/
		page = sg_page(sg_table->sgl);
		*addr = PFN_PHYS(page_to_pfn(page));
		ge2d_dma_buffer_unmap(cfg);
		ret = 0;
	}
	return ret;
error:
	ge2d_log_err("ge2d_dma_buffer_get_phys fail! ret:%d\n", ret);
	return -1;
}

void ge2d_dma_buffer_unmap(struct aml_dma_cfg *cfg)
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
	ge2d_log_dbg("dbuf unmap=0x%p\n", dbuf);
}

static bool is_module_dmabuf(struct dma_buf *dmabuf)
{
	bool ret = false;

	if (dmabuf->ops && dmabuf->ops == &ge2d_dmabuf_ops)
		ret = true;

	return ret;
}

void ge2d_dma_buffer_dma_flush(struct device *dev, int fd)
{
	struct dma_buf *dmabuf;
	struct aml_dma_buf_priv *buf_priv;
	struct aml_dma_buf *buf;
	int ret = 0;

	time_sync_cache_start = ktime_get();
	dmabuf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dmabuf)) {
		ret = -1;
		goto error;
	}
	if (!is_module_dmabuf(dmabuf)) {
		ge2d_log_dbg("dma_flush, dmabuf=0x%p is not allocated by this module\n",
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
		/*coverity[null_field] dev is set in aml_dma_alloc*/
		dma_sync_single_for_device(buf->dev, buf->dma_addr,
					   buf->size, DMA_TO_DEVICE);
	time_sync_cache_end = ktime_get();
	if (ge2d_log_level) {
		ktime_t diff_time;
		int time_ms = 0;

		diff_time = ktime_sub(time_sync_cache_end, time_sync_cache_start);
		time_ms = ktime_to_ms(diff_time);
		ge2d_log_dbg("buffer_dma_flash: ge2d sync cache cost time %d ms\n", time_ms);
	}
put:
	dma_buf_put(dmabuf);
	return;

error:
	ge2d_log_err("ge2d_dma_buffer_dma_flush fail! ret: %d\n", ret);
	return;

}

void ge2d_dma_buffer_cache_flush(struct device *dev, int fd)
{
	struct dma_buf *dmabuf;
	struct aml_dma_buf_priv *buf_priv;
	struct aml_dma_buf *buf;
	int ret = 0;

	dmabuf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dmabuf)) {
		ret = -1;
		goto error;
	}
	if (!is_module_dmabuf(dmabuf)) {
		ge2d_log_dbg("cache_flush, dmabuf=0x%p is not allocated by this module\n",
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
		/*coverity[null_field] dev is set in aml_dma_alloc*/
		dma_sync_single_for_cpu(buf->dev, buf->dma_addr,
					buf->size, DMA_FROM_DEVICE);
put:
	dma_buf_put(dmabuf);
	return;

error:
	ge2d_log_err("ge2d_dma_buffer_cache_flush fail! ret: %d\n", ret);
	return;
}

