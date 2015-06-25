/*
 * Copyright 2014 Red Hat Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors: Ben Skeggs <bskeggs@redhat.com>
 */
#include <subdev/fb.h>

#include "priv.h"

#ifdef __KERNEL__
#include <linux/debugfs.h>
#endif

#ifdef CONFIG_DEBUG_FS
static int nvkm_ltc_debug_init(struct nvkm_ltc_priv *priv);
#endif

struct nvkm_ltc_tags {
	struct kref ref;
	struct list_head head;
	struct nvkm_ltc *ltc;
	struct nvkm_mm_node *mm_node;
	u64 phys;
	u32 length;
};

static LIST_HEAD(tags_list);
static struct mutex tags_lock;

static struct nvkm_ltc_tags *
nvkm_ltc_tags_find(dma_addr_t addr)
{
	struct nvkm_ltc_tags *tags;

	mutex_lock(&tags_lock);
	list_for_each_entry(tags, &tags_list, head) {
		if (unlikely(tags->phys == addr)) {
			mutex_unlock(&tags_lock);
			return tags;
		}
	}
	mutex_unlock(&tags_lock);

	return NULL;
}

static struct nvkm_ltc_tags *
nvkm_ltc_tags_find_by_mm_node(struct nvkm_mm_node *pnode)
{
	struct nvkm_ltc_tags *tags;

	mutex_lock(&tags_lock);
	list_for_each_entry(tags, &tags_list, head) {
		if (unlikely(tags->mm_node == pnode)) {
			mutex_unlock(&tags_lock);
			return tags;
		}
	}
	mutex_unlock(&tags_lock);

	return NULL;
}

static void
nvkm_ltc_tags_get(struct nvkm_ltc_tags *tags)
{
	nv_trace(tags->ltc, "%s() phys=0x%16llx\n", __func__, tags->phys);
	kref_get(&tags->ref);
}

static void
nvkm_ltc_tags_put(struct kref *ref)
{
	struct nvkm_ltc_tags *tags = container_of(ref,
			struct nvkm_ltc_tags, ref);
	struct nvkm_ltc_priv *priv = (void *)tags->ltc;

	nv_trace(tags->ltc, "%s() phys=0x%16llx\n", __func__, tags->phys);
	nvkm_mm_free(&priv->tags, &tags->mm_node);
	mutex_lock(&tags_lock);
	list_del(&tags->head);
	mutex_unlock(&tags_lock);
	kfree(tags);
}

static int
nvkm_ltc_tags_alloc(struct nvkm_ltc *ltc, u32 n, struct nvkm_mm_node **pnode)
{
	struct nvkm_ltc_priv *priv = (void *)ltc;
	struct nvkm_mem *mem = container_of(pnode, struct nvkm_mem, tag);
	struct nvkm_ltc_tags *tags;
	dma_addr_t phys = sg_phys(mem->sg->sgl);
	int ret;

	tags = nvkm_ltc_tags_find(phys);
	if (tags) {
		nvkm_ltc_tags_get(tags);
		*pnode = tags->mm_node;
		return 0;
	}

	tags = kzalloc(sizeof(struct nvkm_ltc_tags), GFP_KERNEL);
	if (!tags) {
		WARN(1, "failed to allocate memory for tags metadata\n");
		return -ENOMEM;
	}

	ret = nvkm_mm_head(&priv->tags, 0, 1, n, n, 1, pnode);
	if (ret) {
		*pnode = NULL;
		kfree(tags);
		return ret;
	}

	kref_init(&tags->ref);
	tags->ltc = ltc;
	tags->mm_node = *pnode;
	tags->phys = phys;
	tags->length = n;
	mutex_lock(&tags_lock);
	list_add(&tags->head, &tags_list);
	mutex_unlock(&tags_lock);

	nv_trace(ltc, "alloc tags n=%u, phys=0x%16llx\n", n, tags->phys);

	return ret;
}

static void
nvkm_ltc_tags_free(struct nvkm_ltc *ltc, struct nvkm_mm_node **pnode)
{
	struct nvkm_ltc_tags *tags = nvkm_ltc_tags_find_by_mm_node(*pnode);

	BUG_ON(!tags);

	kref_put(&tags->ref, nvkm_ltc_tags_put);
	*pnode = NULL;
}

static void
nvkm_ltc_tags_clear(struct nvkm_ltc *ltc, u32 first, u32 count)
{
	const struct nvkm_ltc_impl *impl = (void *)nv_oclass(ltc);
	struct nvkm_ltc_priv *priv = (void *)ltc;
	const u32 limit = first + count - 1;

	BUG_ON((first > limit) || (limit >= priv->num_tags));

	impl->cbc_clear(priv, first, limit);
	impl->cbc_wait(priv);
}

static int
nvkm_ltc_zbc_color_get(struct nvkm_ltc *ltc, int index, const u32 color[4])
{
	const struct nvkm_ltc_impl *impl = (void *)nv_oclass(ltc);
	struct nvkm_ltc_priv *priv = (void *)ltc;
	memcpy(priv->zbc_color[index], color, sizeof(priv->zbc_color[index]));
	impl->zbc_clear_color(priv, index, color);
	return index;
}

static int
nvkm_ltc_zbc_depth_get(struct nvkm_ltc *ltc, int index, const u32 depth)
{
	const struct nvkm_ltc_impl *impl = (void *)nv_oclass(ltc);
	struct nvkm_ltc_priv *priv = (void *)ltc;
	priv->zbc_depth[index] = depth;
	impl->zbc_clear_depth(priv, index, depth);
	return index;
}

int
_nvkm_ltc_init(struct nvkm_object *object)
{
	const struct nvkm_ltc_impl *impl = (void *)nv_oclass(object);
	struct nvkm_ltc_priv *priv = (void *)object;
	int ret, i;

	ret = nvkm_subdev_init(&priv->base.base);
	if (ret)
		return ret;

	for (i = priv->base.zbc_min; i <= priv->base.zbc_max; i++) {
		impl->zbc_clear_color(priv, i, priv->zbc_color[i]);
		impl->zbc_clear_depth(priv, i, priv->zbc_depth[i]);
	}

	return 0;
}

int
nvkm_ltc_create_(struct nvkm_object *parent, struct nvkm_object *engine,
		 struct nvkm_oclass *oclass, int length, void **pobject)
{
	const struct nvkm_ltc_impl *impl = (void *)oclass;
	struct nvkm_ltc_priv *priv;
	int ret;

	ret = nvkm_subdev_create_(parent, engine, oclass, 0, "PLTCG",
				  "l2c", length, pobject);
	priv = *pobject;
	if (ret)
		return ret;

	memset(priv->zbc_color, 0x00, sizeof(priv->zbc_color));
	memset(priv->zbc_depth, 0x00, sizeof(priv->zbc_depth));

	priv->base.base.intr = impl->intr;
	priv->base.tags_alloc = nvkm_ltc_tags_alloc;
	priv->base.tags_free = nvkm_ltc_tags_free;
	priv->base.tags_clear = nvkm_ltc_tags_clear;
	priv->base.zbc_min = 1; /* reserve 0 for disabled */
	priv->base.zbc_max = min(impl->zbc, NVKM_LTC_MAX_ZBC_CNT) - 1;
	priv->base.zbc_color_get = nvkm_ltc_zbc_color_get;
	priv->base.zbc_depth_get = nvkm_ltc_zbc_depth_get;

	mutex_init(&tags_lock);

#ifdef CONFIG_DEBUG_FS
	nvkm_ltc_debug_init(priv);
#endif

	return 0;
}

#ifdef CONFIG_DEBUG_FS

static int ltc_show(struct seq_file *s, void *data)
{
	struct nvkm_ltc_priv *priv = s->private;
	struct nvkm_ltc_tags *tags;

	mutex_lock(&tags_lock);
	list_for_each_entry(tags, &tags_list, head) {
		seq_printf(s, "phys=0x%016llx, length=0x%08x, refcount=%d\n",
				tags->phys, tags->length, atomic_read(&tags->ref.refcount));
	}
	mutex_unlock(&tags_lock);

	return 0;
}

static int ltc_open(struct inode *inode, struct file *file)
{
	return single_open(file, ltc_show, inode->i_private);
}

static const struct file_operations ltc_fops = {
	.open		= ltc_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};
static int nvkm_ltc_debug_init(struct nvkm_ltc_priv *priv)
{
	if (!debugfs_create_file("ltc", S_IRUGO | S_IWUSR,
				 NULL, priv, &ltc_fops))
		return -EINVAL;

	return 0;
}

#endif /* CONFIG_DEBUG_FS */
