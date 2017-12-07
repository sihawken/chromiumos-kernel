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

#include "../i915_selftest.h"
#include "i915_random.h"

#include "mock_gem_device.h"
#include "huge_gem_object.h"

static int assert_page(struct drm_i915_gem_object *obj,
		       unsigned long index,
		       struct page *page)
{
	int err;

	err = i915_gem_object_pin_pages(obj);
	if (err) {
		pr_err("%pS: Failed to pin pages for scratch object, err=%d\n",
		       __builtin_return_address(0), err);
		return err;
	}

	if (i915_gem_object_get_page(obj, index) != page) {
		pr_err("%pS: page[%lu]=%p did not point to the desired page=%p (scratch.page=%p)\n",
		       __builtin_return_address(0), index,
		       i915_gem_object_get_page(obj, index), page,
		       obj->scratch.page);
		err = -EINVAL;
	}

	i915_gem_object_unpin_pages(obj);
	return err;
}

static __always_inline int
assert_scratch_page(struct drm_i915_gem_object *obj, unsigned long index)
{
	return assert_page(obj, index, obj->scratch.page);
}

static int igt_gem_scratch_empty(void *arg)
{
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj;
	int err;

	/* Basic test to ensure we can create an object */

	obj = i915_gem_object_create_scratch(i915, PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	err = assert_scratch_page(obj, 0);
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_linked(void *arg)
{
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src;
	struct page *page;
	int err;

	/* Basic test to ensure we can create a linked object */

	obj = i915_gem_object_create_scratch(i915, PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	err = assert_scratch_page(obj, 0);
	if (err)
		goto out_obj;

	src = i915_gem_object_create_internal(i915, PAGE_SIZE);
	if (IS_ERR(src)) {
		err = PTR_ERR(obj);
		pr_err("create-internal failed, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_object_pin_pages(src);
	if (err) {
		pr_err("Failed to pin source pages\n");
		i915_gem_object_put(src);
		goto out_obj;
	}
	page = i915_gem_object_get_page(src, 0);

	err = i915_gem_scratch_set_pages(obj, 0, 0, src, 0, 0, 1, 1);
	if (err == 0)
		err = assert_page(obj, 0, page);

	i915_gem_object_unpin_pages(src);
	i915_gem_object_put(src);
out_obj:
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_clear(void *arg)
{
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src;
	struct page *page;
	int err;

	obj = i915_gem_object_create_scratch(i915, PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	err = assert_scratch_page(obj, 0);
	if (err)
		goto out_obj;

	src = i915_gem_object_create_internal(i915, PAGE_SIZE);
	if (IS_ERR(src)) {
		err = PTR_ERR(obj);
		pr_err("create-internal failed, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_object_pin_pages(src);
	if (err) {
		pr_err("Failed to pin source pages\n");
		i915_gem_object_put(src);
		goto out_obj;
	}
	page = i915_gem_object_get_page(src, 0);

	err = i915_gem_scratch_set_pages(obj, 0, 0, src, 0, 0, 1, 1);
	if (err == 0)
		err = assert_page(obj, 0, page);

	i915_gem_object_unpin_pages(src);
	i915_gem_object_put(src);
	if (err)
		goto out_obj;

	err = i915_gem_scratch_set_pages(obj, 0, 0, NULL, 0, 0, 1, 1);
	if (err) {
		pr_err("Failed to unlink pages, err=%d\n", err);
		goto out_obj;
	}

	err = assert_scratch_page(obj, 0);

out_obj:
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_1d(void *arg)
{
	const unsigned long npages = 1024;
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src;
	unsigned long index;
	int err;

	obj = i915_gem_object_create_scratch(i915, PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	src = i915_gem_object_create_internal(i915, npages * PAGE_SIZE);
	if (IS_ERR(src)) {
		err = PTR_ERR(obj);
		pr_err("create-internal failed, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_object_pin_pages(src);
	if (err) {
		pr_err("Failed to pin pages for target object, err=%d\n", err);
		goto out_src;
	}

	for (index = 0; err == 0 && index < npages; index++) {
		err = i915_gem_scratch_set_pages(obj, 0, 0,
						 src, index, 0,
						 1, 1);
		if (err) {
			pr_err("Failed to link pages, err=%d\n", err);
			goto out_src_unpin;
		}

		err = i915_gem_object_pin_pages(obj);
		if (err) {
			pr_err("Failed to pin pages for linked scratch object, err=%d\n", err);
			goto out_src_unpin;
		}

		if (i915_gem_object_get_page(obj, 0) == obj->scratch.page) {
			pr_err("Returned scratch page and not linked page!\n");
			err = -EINVAL;
			goto out_unpin;
		}

		if (i915_gem_object_get_page(obj, 0) !=
		    i915_gem_object_get_page(src, index)) {
			pr_err("Unexpected linked page found|\n");
			err = -EINVAL;
			goto out_unpin;
		}
out_unpin:
		i915_gem_object_unpin_pages(obj);
	}

out_src_unpin:
	i915_gem_object_unpin_pages(src);
out_src:
	i915_gem_object_put(src);
out_obj:
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_single(void *arg)
{
	const unsigned long npages = 1024;
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src;
	unsigned long index;
	int err;

	obj = i915_gem_object_create_scratch(i915, npages * PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	src = i915_gem_object_create_internal(i915, PAGE_SIZE);
	if (IS_ERR(src)) {
		err = PTR_ERR(obj);
		pr_err("create-internal failed, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_scratch_set_pages(obj, 0, 1, src, 0, 0, 1, npages);
	i915_gem_object_put(src);
	if (err) {
		pr_err("Failed to link pages, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_object_pin_pages(obj);
	if (err) {
		pr_err("Failed to pin pages for linked scratch object, err=%d\n", err);
		goto out_obj;
	}

	for (index = 0; index < npages; index++) {
		if (i915_gem_object_get_page(obj, index) == obj->scratch.page) {
			pr_err("[%lu] Returned scratch page and not linked page!\n",
			       index);
			err = -EINVAL;
			goto out_unpin;
		}

		if (i915_gem_object_get_page(obj, index) !=
		    i915_gem_object_get_page(obj, 0)) {
			pr_err("[%lu] Returned different page and not linked page!\n",
			       index);
			err = -EINVAL;
			goto out_unpin;
		}
	}

out_unpin:
	i915_gem_object_unpin_pages(obj);
out_obj:
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_repeat(void *arg)
{
	const unsigned long npages = 1024;
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src;
	unsigned long index;
	int err;

	obj = i915_gem_object_create_scratch(i915, npages * PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	src = i915_gem_object_create_internal(i915, PAGE_SIZE);
	if (IS_ERR(src)) {
		err = PTR_ERR(obj);
		pr_err("create-internal failed, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_scratch_set_pages(obj, 0, 1, src, 0, 0, 1, npages);
	i915_gem_object_put(src);
	if (err) {
		pr_err("Failed to link pages, err=%d\n", err);
		goto out_obj;
	}

	err = i915_gem_object_pin_pages(obj);
	if (err) {
		pr_err("Failed to pin pages for linked scratch object, err=%d\n", err);
		goto out_obj;
	}

	for (index = 0; index < npages; index++) {
		if (i915_gem_object_get_page(obj, index) == obj->scratch.page) {
			pr_err("[%lu] Returned scratch page and not linked page!\n",
			       index);
			err = -EINVAL;
			goto out_unpin;
		}

		if (i915_gem_object_get_page(obj, index) !=
		    i915_gem_object_get_page(obj, 0)) {
			pr_err("[%lu] Returned different page and not linked page!\n",
			       index);
			err = -EINVAL;
			goto out_unpin;
		}
	}

out_unpin:
	i915_gem_object_unpin_pages(obj);
out_obj:
	i915_gem_object_put(obj);
out:
	return err;
}

static int igt_gem_scratch_smoketest(void *arg)
{
	const unsigned long npages = 512; /* max mem usage is npages*npages */
	struct drm_i915_private *i915 = arg;
	struct drm_i915_gem_object *obj, *src, *n;
	IGT_TIMEOUT(end_time);
	I915_RND_STATE(rnd);
	RADIX_TREE(pages, GFP_KERNEL);
	LIST_HEAD(source_list);
	unsigned long index;
	int err;

	obj = i915_gem_object_create_scratch(i915, npages * PAGE_SIZE);
	if (IS_ERR(obj)) {
		err = PTR_ERR(obj);
		pr_err("create-scratch failed, err=%d\n", err);
		goto out;
	}

	for (index = 0; index < npages; index++)
		radix_tree_insert(&pages, index, obj->scratch.page);

	do {
		unsigned int dst_stride, src_stride, height, width;
		unsigned int dst_offset, src_offset;
		unsigned int x, y;

		dst_stride = i915_prandom_u32_max_state(npages, &rnd);
		src_stride = i915_prandom_u32_max_state(npages, &rnd);
		width = i915_prandom_u32_max_state(min(dst_stride, src_stride), &rnd) + 1;
		height = i915_prandom_u32_max_state(npages / max(dst_stride, src_stride), &rnd) + 1;

		dst_offset = i915_prandom_u32_max_state(npages - dst_stride * (height - 1) - width, &rnd);
		src_offset = i915_prandom_u32_max_state(npages - src_stride * (height - 1) - width, &rnd);

		if (prandom_u32_state(&rnd) % 4 == 0) {
			pr_debug("Inserting new object dst=(.offset=%d, .stride=%d), src=(.offset=%d, .stride=%d), size=%dx%d\n",
				 dst_offset, dst_stride,
				 src_offset, src_stride,
				 width, height);
			src = i915_gem_object_create_internal(i915, npages * PAGE_SIZE);
			if (IS_ERR(src)) {
				err = PTR_ERR(obj);
				pr_err("create-internal failed, err=%d\n", err);
				goto out_obj;
			}

			err = i915_gem_object_pin_pages(src);
			if (err) {
				if (err == -ENOSPC) {
					/* Suppress the inevitable
					 * out-of-SWIOTLB space and just bail.
					 */
					err = 0;
				} else  {
					pr_err("Failed to pin source pages, err=%d\n", err);
				}
				i915_gem_object_put(src);
				goto out_obj;
			}
			for (y = 0; y < height; y++) {
				unsigned s = src_offset + src_stride * y;
				unsigned d = dst_offset + dst_stride * y;
				for (x = 0; x < width; x++) {
					radix_tree_delete(&pages, d + x);
					radix_tree_insert(&pages, d + x,
							  i915_gem_object_get_page(src, s + x));
				}
			}

			/* Keep the pages pinned to avoid migration */
			list_add(&src->st_link, &source_list);
		} else {
			pr_debug("Clearing region %dx%d, offset=%d, stride=%d\n",
				 width, height, dst_offset, dst_stride);
			src = NULL;
			for (y = 0; y < height; y++) {
				unsigned d = dst_offset + dst_stride * y;
				for (x = 0; x < width; x++) {
					radix_tree_delete(&pages, d + x);
					radix_tree_insert(&pages, d + x,
							  obj->scratch.page);
				}
			}
		}

		err = i915_gem_scratch_set_pages(obj, dst_offset, dst_stride,
						 src, src_offset, src_stride,
						 width, height);
		if (err) {
			pr_err("Failed to link pages, err=%d\n", err);
			goto out_obj;
		}

		err = i915_gem_object_pin_pages(obj);
		if (err) {
			if (err == -ENOSPC) {
				/* Suppress the inevitable
				 * out-of-SWIOTLB space and just bail.
				 */
				err = 0;
			} else  {
				pr_err("Failed to pin target pages, err=%d\n",
				       err);
			}
			goto out_obj;
		}

		for (index = 0; index < npages; index++) {
			err = assert_page(obj, index, radix_tree_lookup(&pages, index));
			if (err)
				break;
		}
		i915_gem_object_unpin_pages(obj);
	} while (err == 0 && !__igt_timeout(end_time, NULL));

out_obj:
	list_for_each_entry_safe(src, n, &source_list, st_link) {
		i915_gem_object_unpin_pages(src);
		i915_gem_object_put(src);
	}
	for (index = 0; index < npages; index++)
		radix_tree_delete(&pages, index);
	i915_gem_object_put(obj);
out:
	return err;
}

int i915_gem_scratch_mock_selftests(void)
{
	static const struct i915_subtest tests[] = {
		SUBTEST(igt_gem_scratch_empty),
		SUBTEST(igt_gem_scratch_linked),
		SUBTEST(igt_gem_scratch_clear),
		SUBTEST(igt_gem_scratch_1d),
		SUBTEST(igt_gem_scratch_single),
		SUBTEST(igt_gem_scratch_repeat),
		SUBTEST(igt_gem_scratch_smoketest),
	};
	struct drm_i915_private *i915;
	int err;

	i915 = mock_gem_device();
	if (!i915)
		return -ENOMEM;

	err = i915_subtests(tests, i915);

	drm_dev_unref(&i915->drm);
	return err;
}

int i915_gem_scratch_live_selftests(struct drm_i915_private *i915)
{
	static const struct i915_subtest tests[] = {
	};

	return i915_subtests(tests, i915);
}
