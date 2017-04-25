
#ifndef RKISP_DRV_H_
#define RKISP_DRV_H_

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

#define RKISP_MAX_SUBDEV 3
#define RKISP_MAX_BUS_CLK 4

struct rkisp_buffer {
	struct vb2_buffer vb2_buf;
	struct list_head list;
};

struct rkisp_device {
	struct v4l2_device v4l2_dev;
	struct v4l2_async_notifier notifier;
	struct v4l2_async_subdev asd;
	struct v4l2_subdev *sd;
	struct video_device vdev;
	struct vb2_queue vb2_q;
	struct v4l2_format format;

	struct mutex lock;

	spinlock_t qlock;
	struct list_head buf_list;
	struct rkisp_buffer *active;

	struct device *dev;
	void __iomem *base;
	struct phy *phy;
	struct clk *clk_isp;
	struct clk *bus_clk[RKISP_MAX_BUS_CLK];
	int irq;
};

#endif
