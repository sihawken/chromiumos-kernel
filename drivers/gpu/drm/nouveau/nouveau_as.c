/*
 * Copyright (C) 2008 Ben Skeggs.
 * All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial
 * portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE COPYRIGHT OWNER(S) AND/OR ITS SUPPLIERS BE
 * LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
 * OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
 * WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 */

#include <linux/workqueue.h>
#include <sync.h>

#include "nouveau_drm.h"
#include "nouveau_as.h"
#include "nouveau_abi16.h"

int
nouveau_as_ioctl_alloc(struct drm_device *dev, void *data,
		       struct drm_file *file_priv)
{
	struct nouveau_abi16 *abi16 = nouveau_abi16_get(file_priv, dev);
	struct nouveau_cli *cli = nouveau_cli(file_priv);
	struct drm_nouveau_as_alloc *req = data;
	u32 page_shift;
	int ret = 0;

	if (unlikely(!abi16))
		return -ENOMEM;

	/* Check for NPOT page size. */
	page_shift = ffs(req->page_size) - 1;
	if (req->page_size & ~(1 << page_shift))
		return nouveau_abi16_put(abi16, -EINVAL);

	if (req->flags & NOUVEAU_AS_ALLOC_FIXED_ADDRESS)
		ret = nvkm_vm_as_alloc_at_offset(cli->vm, req->address,
						 req->pages * req->page_size,
						 page_shift);
	else {
		u64 address;

		ret = nvkm_vm_as_alloc(cli->vm, req->align,
				       req->pages * req->page_size,
				       page_shift, &address);
		if (!ret)
			req->address = address;
	}

	return nouveau_abi16_put(abi16, ret);
}

int
nouveau_as_ioctl_free(struct drm_device *dev, void *data,
		      struct drm_file *file_priv)
{
	struct nouveau_abi16 *abi16 = nouveau_abi16_get(file_priv, dev);
	struct nouveau_cli *cli = nouveau_cli(file_priv);
	struct drm_nouveau_as_free *req = data;
	int ret = 0;

	if (unlikely(!abi16))
		return -ENOMEM;

	ret = nvkm_vm_as_free(cli->vm, req->address);

	return nouveau_abi16_put(abi16, ret);
}
