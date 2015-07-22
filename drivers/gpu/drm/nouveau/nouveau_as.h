#ifndef __NOUVEAU_AS_H__
#define __NOUVEAU_AS_H__

extern int nouveau_as_ioctl_alloc(struct drm_device *, void *,
				  struct drm_file *);
extern int nouveau_as_ioctl_free(struct drm_device *, void *,
				  struct drm_file *);

#endif
