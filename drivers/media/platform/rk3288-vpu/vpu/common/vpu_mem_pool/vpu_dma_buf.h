#ifndef _VPU_DMA_BUF_H_
#define _VPU_DMA_BUF_H_

#include "../include/vpu_mem.h"
/*#include "classmagic.h"*/

#define vpu_dmabuf_dev_fields \
	int (*alloc)(struct vpu_dmabuf_dev *dev, \
		     int size, struct vpumem_linear **data); \
	int (*free)(struct vpu_dmabuf_dev *dev, \
		    struct vpumem_linear *idata); \
	int (*map)(struct vpu_dmabuf_dev *dev, int origin_fd, int size, \
		   struct vpumem_linear **data); \
	int (*unmap)(struct vpu_dmabuf_dev *dev, \
		     struct vpumem_linear *idata); \
	int (*share)(struct vpu_dmabuf_dev *dev, struct vpumem_linear *idata, \
		     struct vpumem_linear **out_data); \
	int (*reserve)(struct vpumem_linear *idata, \
		       int origin_fd, void *priv); \
	int (*get_origin_fd)(struct vpumem_linear *idata); \
	int (*get_fd)(struct vpumem_linear *idata); \
	int (*get_ref)(struct vpumem_linear *idata); \
	void *(*get_priv)(struct vpumem_linear *idata);

struct vpu_dmabuf_dev {
	vpu_dmabuf_dev_fields
};

inline int vpu_mem_judge_used_heaps_type(void);

int vpu_dmabuf_open(unsigned long align, struct vpu_dmabuf_dev **dev,
		    char *title);
int vpu_dmabuf_close(struct vpu_dmabuf_dev *dev);

#endif
