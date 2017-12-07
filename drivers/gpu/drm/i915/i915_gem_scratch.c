/*
 * Copyright © 2017 Intel Corporation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 *
 */

#include <linux/interval_tree.h>

#include <drm/drmP.h>
#include <drm/i915_drm.h>

#include "i915_drv.h"
#include "i915_gem_object.h"

static inline bool
i915_gem_object_has_pages(struct drm_i915_gem_object *obj)
{
	return !IS_ERR_OR_NULL(READ_ONCE(obj->mm.pages));
}


struct i915_gem_scratch_link {
	struct interval_tree_node it;
	struct drm_i915_gem_object *target;
	u64 target_index;

	struct list_head link;
};

static struct sg_table *i915_gem_scratch_get_pages(struct drm_i915_gem_object *obj)
{
	const int num_pages = obj->base.size >> PAGE_SHIFT;
	const struct rb_node *rb;
	struct sg_table *st;
	struct page **pvec;
	u64 index;
	int err;

	lockdep_assert_held(&obj->mm.lock);

	pvec = kvmalloc_array(num_pages, sizeof(*pvec), GFP_KERNEL);
	if (!pvec)
		return ERR_PTR(-ENOMEM);

	st = kmalloc(sizeof(*st), GFP_KERNEL);
	if (!st) {
		err = -ENOMEM;
		goto err_pvec;
	}

	index = 0;
	for (rb = rb_first(&obj->scratch.links); rb; rb = rb_next(rb)) {
		const struct i915_gem_scratch_link *link =
			rb_entry(rb, typeof(*link), it.rb);
		u64 src;

		GEM_BUG_ON(index > link->it.start);
		GEM_BUG_ON(link->it.last >= num_pages);

		for (; index < link->it.start; index++)
			pvec[index] = obj->scratch.page;

		err = i915_gem_object_pin_pages(link->target);
		if (err)
			goto err_st;

		src = link->target_index;
		for (; index <= link->it.last; index++) {
			pvec[index] = i915_gem_object_get_page(link->target,
							       src++);
			get_page(pvec[index]);
		}

		i915_gem_object_unpin_pages(link->target);
	}
	for (; index < num_pages; index++)
		pvec[index] = obj->scratch.page;

	err = sg_alloc_table_from_pages(st, pvec, num_pages,
					0, num_pages << PAGE_SHIFT,
					GFP_KERNEL);
	if (err)
		goto err_st;

	err = i915_gem_gtt_prepare_pages(obj, st);
	if (err)
		goto err_sg;

	kvfree(pvec);
	return st;

err_sg:
	sg_free_table(st);
err_st:
	while (index--) {
		if (pvec[index] != obj->scratch.page)
			put_page(pvec[index]);
	}
	kfree(st);
err_pvec:
	kvfree(pvec);
	return ERR_PTR(err);
}

static void
i915_gem_scratch_put_pages(struct drm_i915_gem_object *obj,
			   struct sg_table *pages)
{
	struct sgt_iter sgt_iter;
	struct page *page;

	if (obj->mm.madv != I915_MADV_WILLNEED)
		obj->mm.dirty = false;

	i915_gem_gtt_finish_pages(obj, pages);

	for_each_sgt_page(page, sgt_iter, pages) {
		if (page == obj->scratch.page)
			continue;

		if (obj->mm.dirty)
			set_page_dirty(page);

		mark_page_accessed(page);
		put_page(page);
	}
	obj->mm.dirty = false;

	sg_free_table(pages);
	kfree(pages);
}

static void
i915_gem_scratch_release(struct drm_i915_gem_object *obj)
{
	struct i915_gem_scratch_link *link, *n;

	rbtree_postorder_for_each_entry_safe(link, n,
					     &obj->scratch.links,
					     it.rb) {
		i915_gem_object_put(link->target);
		kfree(link);
	}

	put_page(obj->scratch.page);
}

static const struct drm_i915_gem_object_ops i915_gem_scratch_ops = {
	.flags = I915_GEM_OBJECT_HAS_STRUCT_PAGE |
		 I915_GEM_OBJECT_IS_SHRINKABLE,
	.get_pages = i915_gem_scratch_get_pages,
	.put_pages = i915_gem_scratch_put_pages,
	.release = i915_gem_scratch_release,
};

struct drm_i915_gem_object *
i915_gem_object_create_scratch(struct drm_i915_private *i915, u64 size)
{
	struct drm_i915_gem_object *obj;

	if (overflows_type(size, obj->base.size))
		return ERR_PTR(-E2BIG);

	obj = i915_gem_object_alloc(i915);
	if (!obj)
		return ERR_PTR(-ENOMEM);

	drm_gem_private_object_init(&i915->drm, &obj->base, size);
	i915_gem_object_init(obj, &i915_gem_scratch_ops);
	obj->base.read_domains = I915_GEM_DOMAIN_GTT;

	obj->cache_level = I915_CACHE_NONE;
	obj->cache_dirty = true;

	obj->scratch.links = RB_ROOT;
	obj->scratch.page = alloc_page(GFP_KERNEL | __GFP_ZERO);

	return obj;
}

static int split_link(struct drm_i915_gem_object *dst,
		      struct i915_gem_scratch_link *link,
		      u64 start, u64 last)
{
	if (start <= link->it.start && last >= link->it.last) {
		i915_gem_object_put(link->target);
		kfree(link);
	} else if (start > link->it.start && last < link->it.last) {
		struct i915_gem_scratch_link old = *link;

		link->it.last = start - 1;
		GEM_BUG_ON(link->it.last < link->it.start);
		interval_tree_insert(&link->it, &dst->scratch.links);

		link = kmalloc(sizeof(*link), GFP_KERNEL);
		if (!link)
			return -ENOMEM;

		link->it.start = last + 1;
		link->it.last = old.it.last;
		GEM_BUG_ON(link->it.last < link->it.start);
		interval_tree_insert(&link->it, &dst->scratch.links);

		link->target = i915_gem_object_get(old.target);
		link->target_index = old.target_index;
		link->target_index += link->it.start - old.it.start;
	} else if (start > link->it.start) {
		GEM_BUG_ON(link->it.last > last);

		link->it.last = start - 1;
		GEM_BUG_ON(link->it.last < link->it.start);
		interval_tree_insert(&link->it, &dst->scratch.links);
	} else {
		u64 old_it_start = link->it.start;

		GEM_BUG_ON(link->it.start < start);

		link->it.start = last + 1;
		GEM_BUG_ON(link->it.last < link->it.start);
		interval_tree_insert(&link->it, &dst->scratch.links);
		link->target_index += link->it.start - old_it_start;
	}

	return 0;
}

int i915_gem_scratch_set_pages(struct drm_i915_gem_object *dst,
			       u64 dst_offset, u64 dst_stride,
			       struct drm_i915_gem_object *src,
			       u64 src_offset, u64 src_stride,
			       u64 width, u64 height)
{
	struct drm_i915_private *i915 = to_i915(dst->base.dev);
	int err;

	GEM_BUG_ON(width == 0 || height == 0);

	if (dst->ops != &i915_gem_scratch_ops)
		return -EINVAL;

	if (src) {
		if (src->ops == &i915_gem_scratch_ops)
			return -EINVAL;

		if (!i915_gem_object_has_struct_page(src))
			return -EINVAL;
	}

	/*
	 * Invalidate the existing instantation of dst->mm.pages, setting
	 * dst->mm.page = NULL and forcing all users to reacquire them,
	 * thereby calling get_pages and acquiring the new page tree.
	 */
	mutex_lock(&dst->mm.lock);
	if (i915_gem_object_has_pages(dst)) {
		mutex_unlock(&dst->mm.lock);

		err = i915_gem_object_wait(dst,
					   I915_WAIT_INTERRUPTIBLE |
					   I915_WAIT_ALL,
					   MAX_SCHEDULE_TIMEOUT,
					   NULL);
		if (err)
			return err;

		err = mutex_lock_interruptible(&i915->drm.struct_mutex);
		if (err)
			return err;

		err = i915_gem_object_unbind(dst);
		if (err) {
			mutex_unlock(&i915->drm.struct_mutex);
			return err;
		}

		__i915_gem_object_put_pages(dst, I915_MM_NORMAL);

		/* Don't talk to me about fairness. */
		mutex_lock(&dst->mm.lock);
		mutex_unlock(&i915->drm.struct_mutex);

		/* We lost the race; don't ask. */
		if (i915_gem_object_has_pages(dst)) {
			mutex_unlock(&dst->mm.lock);
			return -EBUSY;
		}
	}

	if (dst_stride == width && src_stride == width) {
		width *= height;
		height = 1;
	}

	GEM_BUG_ON(i915_gem_object_has_pages(dst));
	while (height--) {
		struct i915_gem_scratch_link *link;
		struct interval_tree_node *it;
		u64 start = dst_offset;
		u64 last = start + width - 1;

		GEM_BUG_ON(overflows_type(start, link->it.start));
		GEM_BUG_ON(overflows_type(last, link->it.last));

		GEM_BUG_ON(dst_offset + width > dst->base.size >> PAGE_SHIFT);

		it = interval_tree_iter_first(&dst->scratch.links, start, last);
		if (it) {
			struct i915_gem_scratch_link *next;
			LIST_HEAD(list);

			do {
				link = container_of(it, typeof(*link), it);
				list_add(&link->link, &list);
			} while ((it = interval_tree_iter_next(it, start, last)));

			list_for_each_entry_safe(link, next, &list, link) {
				interval_tree_remove(&link->it,
						     &dst->scratch.links);

				err = split_link(dst, link, start, last);
				if (err)
					goto unlock;
			}
		}

		if (src) {
			GEM_BUG_ON(src_offset + width > src->base.size >> PAGE_SHIFT);

			link = kmalloc(sizeof(*link), GFP_KERNEL);
			if (!link) {
				err = -ENOMEM;
				goto unlock;
			}

			link->it.start = start;
			link->it.last = last;
			GEM_BUG_ON(link->it.last < link->it.start);
			interval_tree_insert(&link->it, &dst->scratch.links);

			link->target = i915_gem_object_get(src);
			link->target_index = src_offset;
		}

		dst_offset += dst_stride;
		src_offset += src_stride;
	}

unlock:
	mutex_unlock(&dst->mm.lock);
	return err;
}

#if IS_ENABLED(CONFIG_DRM_I915_SELFTEST)
#include "selftests/i915_gem_scratch.c"
#endif
