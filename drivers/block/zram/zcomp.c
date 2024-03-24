// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2014 Sergey Senozhatsky.
 */

#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <linux/crypto.h>
#include <linux/vmalloc.h>

#include "zcomp.h"

static const char * const backends[] = {
#if IS_ENABLED(CONFIG_CRYPTO_LZO)
	"lzo",
	"lzo-rle",
#endif
#if IS_ENABLED(CONFIG_CRYPTO_LZ4)
	"lz4",
#endif
#if IS_ENABLED(CONFIG_CRYPTO_LZ4HC)
	"lz4hc",
#endif
#if IS_ENABLED(CONFIG_CRYPTO_842)
	"842",
#endif
#if IS_ENABLED(CONFIG_CRYPTO_ZSTD)
	"zstd",
#endif
};

static void zcomp_strm_free(struct zcomp_strm *zstrm)
{
	if (!IS_ERR_OR_NULL(zstrm->tfm))
		crypto_free_comp(zstrm->tfm);
	vfree(zstrm->buffer);
}

static struct zcomp_strm *zcomp_strm_alloc(struct zcomp *comp)
{
	struct zcomp_strm *strm;

	strm = kmalloc(sizeof(*strm), GFP_KERNEL);
	if (!strm)
		return NULL;

	INIT_LIST_HEAD(&strm->list);
	strm->tfm = crypto_alloc_comp(comp->name, 0, 0);
	/*
	 * allocate 2 pages. 1 for compressed data, plus 1 extra for the
	 * case when compressed size is larger than the original one
	 */
	strm->buffer = vzalloc(2 * PAGE_SIZE);
	if (IS_ERR_OR_NULL(strm->tfm) || !strm->buffer) {
		zcomp_strm_free(strm);
		return NULL;
	}

	return strm;
}

bool zcomp_available_algorithm(const char *comp)
{
	/*
	 * Crypto does not ignore a trailing new line symbol,
	 * so make sure you don't supply a string containing
	 * one.
	 * This also means that we permit zcomp initialisation
	 * with any compressing algorithm known to crypto api.
	 */
	return crypto_has_comp(comp, 0, 0) == 1;
}

/* show available compressors */
ssize_t zcomp_available_show(const char *comp, char *buf)
{
	bool known_algorithm = false;
	ssize_t sz = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(backends); i++) {
		if (!strcmp(comp, backends[i])) {
			known_algorithm = true;
			sz += scnprintf(buf + sz, PAGE_SIZE - sz - 2,
					"[%s] ", backends[i]);
		} else {
			sz += scnprintf(buf + sz, PAGE_SIZE - sz - 2,
					"%s ", backends[i]);
		}
	}

	/*
	 * Out-of-tree module known to crypto api or a missing
	 * entry in `backends'.
	 */
	if (!known_algorithm && crypto_has_comp(comp, 0, 0) == 1)
		sz += scnprintf(buf + sz, PAGE_SIZE - sz - 2,
				"[%s] ", comp);

	sz += scnprintf(buf + sz, PAGE_SIZE - sz, "\n");
	return sz;
}

struct zcomp_strm *zcomp_stream_get(struct zcomp *comp)
{
	struct zcomp_strm *strm;

	while (1) {
		spin_lock(&comp->idle_lock);
		if (!list_empty(&comp->idle_strm)) {
			strm = list_first_entry(&comp->idle_strm,
						struct zcomp_strm,
						list);
			list_del(&strm->list);
			spin_unlock(&comp->idle_lock);
			return strm;
		}

		if (comp->num_strm > num_online_cpus()) {
			spin_unlock(&comp->idle_lock);
			wait_event(comp->idle_wait,
				   !list_empty(&comp->idle_strm));
			continue;
		}

		comp->num_strm++;
		spin_unlock(&comp->idle_lock);

		strm = zcomp_strm_alloc(comp);
		if (strm)
			break;

		spin_lock(&comp->idle_lock);
		comp->num_strm--;
		spin_unlock(&comp->idle_lock);
		wait_event(comp->idle_wait, !list_empty(&comp->idle_strm));
	}
	return strm;
}

struct zcomp_strm *zcomp_stream_get_in_atomic(struct zcomp *comp)
{
	struct zcomp_strm *strm = NULL;

	/* Make sure that this is called from actual atomic context */
	WARN_ON_ONCE(!in_atomic());

	spin_lock(&comp->idle_lock);
	if (!list_empty(&comp->idle_strm)) {
		strm = list_first_entry(&comp->idle_strm,
					struct zcomp_strm,
					list);
		list_del(&strm->list);
	}
	spin_unlock(&comp->idle_lock);

	return strm;
}

void zcomp_stream_put(struct zcomp *comp, struct zcomp_strm *strm)
{
	spin_lock(&comp->idle_lock);
	if (comp->num_strm <= num_online_cpus()) {
		list_add(&strm->list, &comp->idle_strm);
		spin_unlock(&comp->idle_lock);
		wake_up(&comp->idle_wait);
		return;
	}

	comp->num_strm--;
	spin_unlock(&comp->idle_lock);
	zcomp_strm_free(strm);
}

int zcomp_compress(struct zcomp_strm *zstrm,
		const void *src, unsigned int *dst_len)
{
	/*
	 * Our dst memory (zstrm->buffer) is always `2 * PAGE_SIZE' sized
	 * because sometimes we can endup having a bigger compressed data
	 * due to various reasons: for example compression algorithms tend
	 * to add some padding to the compressed buffer. Speaking of padding,
	 * comp algorithm `842' pads the compressed length to multiple of 8
	 * and returns -ENOSP when the dst memory is not big enough, which
	 * is not something that ZRAM wants to see. We can handle the
	 * `compressed_size > PAGE_SIZE' case easily in ZRAM, but when we
	 * receive -ERRNO from the compressing backend we can't help it
	 * anymore. To make `842' happy we need to tell the exact size of
	 * the dst buffer, zram_drv will take care of the fact that
	 * compressed buffer is too big.
	 */
	*dst_len = PAGE_SIZE * 2;

	return crypto_comp_compress(zstrm->tfm,
			src, PAGE_SIZE,
			zstrm->buffer, dst_len);
}

int zcomp_decompress(struct zcomp_strm *zstrm,
		const void *src, unsigned int src_len, void *dst)
{
	unsigned int dst_len = PAGE_SIZE;

	return crypto_comp_decompress(zstrm->tfm,
			src, src_len,
			dst, &dst_len);
}

void zcomp_destroy(struct zcomp *comp)
{
	while (!list_empty(&comp->idle_strm)) {
		struct zcomp_strm *strm;

		strm = list_first_entry(&comp->idle_strm,
					struct zcomp_strm,
					list);
		list_del(&strm->list);
		zcomp_strm_free(strm);
	}
	kfree(comp);
}

/*
 * search available compressors for requested algorithm.
 * allocate new zcomp and initialize it. return compressing
 * backend pointer or ERR_PTR if things went bad. ERR_PTR(-EINVAL)
 * if requested algorithm is not supported, ERR_PTR(-ENOMEM) in
 * case of allocation error, or any other error potentially
 * returned by zcomp_init().
 */
struct zcomp *zcomp_create(const char *alg)
{
	struct zcomp_strm *strm;
	struct zcomp *comp;

	/*
	 * Crypto API will execute /sbin/modprobe if the compression module
	 * is not loaded yet. We must do it here, otherwise we are about to
	 * call /sbin/modprobe under CPU hot-plug lock.
	 */
	if (!zcomp_available_algorithm(alg))
		return ERR_PTR(-EINVAL);

	comp = kzalloc(sizeof(struct zcomp), GFP_KERNEL);
	if (!comp)
		return ERR_PTR(-ENOMEM);

	comp->name = alg;
	INIT_LIST_HEAD(&comp->idle_strm);
	spin_lock_init(&comp->idle_lock);
	init_waitqueue_head(&comp->idle_wait);

	/*
	 * Guarantee at lest one stream per-comp.
	 *
	 * This is especially important for secondary streams (recompression),
	 * because for those stream_get() is called from atomic context which
	 * does not permit dynamic resizing.
	 */
	strm = zcomp_strm_alloc(comp);
	if (!strm) {
		zcomp_destroy(comp);
		return ERR_PTR(-ENOMEM);
	}

	list_add(&strm->list, &comp->idle_strm);
	comp->num_strm++;

	return comp;
}
