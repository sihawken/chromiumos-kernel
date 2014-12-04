/*
 * Copyright (c) 2013-2014, NVIDIA CORPORATION.  All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/clk.h>

#include <media/soc_camera.h>
#include <media/soc_mediabus.h>
#include <media/v4l2-ioctl.h>

#include <uapi/linux/tegra_camera_dummy.h>

#include "common.h"

struct dummy_camera_clk {
	const char	*name;
	struct clk	*clk;
	u32		freq;
};

struct dummy_camera {
	struct tegra_camera		cam;
};

/* Clock settings for camera */
static struct dummy_camera_clk dummy_clks[] = {
	{
		.name = "csus",
		.freq = 0,
	},
	{
		.name = "cilab",
		.freq = 102000000,
	},
	{
		.name = "cilcd",
		.freq = 102000000,
	},
	{
		.name = "cile",
		.freq = 102000000,
	},
	{
		.name = "vi_sensor",
		.freq = 24000000,
	},
	{
		.name = "vi_sensor2",
		.freq = 24000000,
	},
	{
		.name = "cam_mclk",
		.freq = 24000000,
	},
	{
		.name = "cam_mclk2",
		.freq = 24000000,
	},
	{
		.name = "vim2_clk",
		.freq = 24000000,
	},
};

static struct tegra_camera *dummy_alloc_cam(struct platform_device *pdev)
{
        return devm_kzalloc(&pdev->dev, sizeof(struct dummy_camera),
			    GFP_KERNEL);
}

static int dummy_ops_init(struct tegra_camera *cam)
{
	struct platform_device *pdev = cam->pdev;
	struct dummy_camera_clk *dummy_clk;
	int i;

	/* Init clocks */
	for (i = 0; i < ARRAY_SIZE(dummy_clks); i++) {
		dummy_clk = &dummy_clks[i];

		dummy_clk->clk = devm_clk_get(&pdev->dev, dummy_clk->name);
		if (IS_ERR_OR_NULL(dummy_clk->clk)) {
			dev_err(&pdev->dev, "Failed to get clock %s.\n",
				dummy_clk->name);
			return PTR_ERR(dummy_clk->clk);
		}
	}

	return 0;
}

static void dummy_ops_deinit(struct tegra_camera *cam)
{
	struct dummy_camera_clk *dummy_clk;
	int i;

	/* Free clocks */
	for (i = 0; i < ARRAY_SIZE(dummy_clks); i++) {
		dummy_clk = &dummy_clks[i];

		if (dummy_clk->clk)
			clk_put(dummy_clk->clk);
	}
}

static int dummy_clock_start(struct tegra_camera *cam)
{
	struct dummy_camera_clk *dummy_clk;
	int i;

	for (i = 0; i < ARRAY_SIZE(dummy_clks); i++) {
		dummy_clk = &dummy_clks[i];

		if (dummy_clk->clk) {
			clk_prepare_enable(dummy_clk->clk);
			if (dummy_clk->freq > 0)
				clk_set_rate(dummy_clk->clk, dummy_clk->freq);
		}
	}

	return 0;
}

static void dummy_clock_stop(struct tegra_camera *cam)
{
	struct dummy_camera_clk *dummy_clk;
	int i;

	for (i = ARRAY_SIZE(dummy_clks) - 1; i >= 0; i--) {
		dummy_clk = &dummy_clks[i];

		if (dummy_clk->clk)
			clk_disable_unprepare(dummy_clk->clk);
	}
}

static int dummy_activate(struct tegra_camera *cam)
{
	return 0;
}

static void dummy_deactivate(struct tegra_camera *cam)
{
}

static bool dummy_port_is_valid(struct tegra_camera_port *cam_port)
{
	/* Make sure port is in the valid range. */
	if ((cam_port->port < TEGRA_CAMERA_PORT_VIP) ||
	    (cam_port->port >= TEGRA_CAMERA_PORT_NUM))
		return 0;

	/* For CSI, make sure the number of lanes is valid (1, 2, or 4). */
	if ((cam_port->port == TEGRA_CAMERA_PORT_CSI_A) ||
	    (cam_port->port == TEGRA_CAMERA_PORT_CSI_B)) {
		if ((cam_port->num_lanes != 1) &&
		    (cam_port->num_lanes != 2) &&
		    (cam_port->num_lanes != 4))
			return 0;
	}

	/*
	 * Lanes 0 and 1 form CILA, and can be used for 1 or 2 lane support.
	 * Lanes 2 and 3 form CILB, and can be used for 1 or 2 lane support.
	 * Lanes 4 and 5 form CILC, and can be used for 1 or 2 lane support.
	 * Lanes 6 and 7 form CILD, and can be used for 1 or 2 lane support..
	 * Lane 8 forms CILE, and .can be used for 1 lane support.
	 *
	 * CILA and CILB can team together for 4-lane support.  Likewise,
	 * CILC and CILD can team together for 4-lane support.
	 *
	 * Each CIL has a clock.  CILA's clock is 0, CILB's clock is 1, etc.
	 * all the way to CILE, which is clock 4.
	 *
	 * When teaming CILA and CILB, either clock 0 or 1 can be used.
	 * Likewise, when teaming CILC and CILD, either clock 2 or 3 can be
	 * used.  CILE must use clock 4.
	 */
	if (cam_port->cila_used && cam_port->cilb_used) {
		if ((cam_port->clk_lane != 0) && (cam_port->clk_lane != 1))
			return false;
	} else if (cam_port->cilc_used && cam_port->cild_used) {
		if ((cam_port->clk_lane != 2) && (cam_port->clk_lane != 3))
			return false;
	} else if (cam_port->cila_used) {
		if (cam_port->clk_lane != 0)
			return false;
	} else if (cam_port->cilb_used) {
		if (cam_port->clk_lane != 1)
			return false;
	} else if (cam_port->cilc_used) {
		if (cam_port->clk_lane != 2)
			return false;
	} else if (cam_port->cild_used) {
		if (cam_port->clk_lane != 3)
			return false;
	} else if (cam_port->cile_used) {
		if (cam_port->clk_lane != 4)
			return false;
	}

	return true;
}

static s32 dummy_bytes_per_line(u32 width, const struct soc_mbus_pixelfmt *mf)
{
        return soc_mbus_bytes_per_line(width, mf);
}

static int dummy_capture_frame(struct tegra_camera *cam,
				struct tegra_camera_buffer *buf)
{
	struct vb2_buffer *vb = &buf->vb;

	/*
	 * TBD: This dummy function just completes a request without actually
	 * doing anything.
	 */
	spin_lock_irq(&cam->videobuf_queue_lock);

	do_gettimeofday(&vb->v4l2_buf.timestamp);
	vb->v4l2_buf.field = cam->field;

	vb2_buffer_done(vb, VB2_BUF_STATE_DONE);

	spin_unlock_irq(&cam->videobuf_queue_lock);

	return 0;
}

static long dummy_private_ioctl(struct file *file, void *fh, bool valid_prio,
				 unsigned int cmd, void *arg)
{
	struct soc_camera_device *icd = file->private_data;
	struct v4l2_subdev *sd = soc_camera_to_subdev(icd);
	struct tegra_camera_port *cam_port = icd->host_priv;
	int ret;

	switch (cmd) {
	case VIDIOC_TEGRA_CAMERA_INITPARAMS: {
		struct tegra_camera_initparams initparams;
		struct v4l2_cropcap cropcap;
		struct v4l2_crop crop;

		memset(&initparams, 0, sizeof(initparams));

		/* Get pixel array size */
		cropcap.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		ret = v4l2_subdev_call(sd, video, cropcap, &cropcap);
		if (ret < 0)
			return ret;
		initparams.sensor_pixel_array_width = cropcap.bounds.width;
		initparams.sensor_pixel_array_height = cropcap.bounds.height;

		/* Get active rectangle */
		ret = v4l2_subdev_call(sd, video, g_crop, &crop);
		if (ret < 0) {
			initparams.sensor_active_array_left = 0;
			initparams.sensor_active_array_top = 0;
			initparams.sensor_active_array_width =
				cropcap.bounds.width;
			initparams.sensor_active_array_height =
				cropcap.bounds.height;
		} else {
			initparams.sensor_active_array_left = crop.c.left;
			initparams.sensor_active_array_top = crop.c.top;
			initparams.sensor_active_array_width = crop.c.width;
			initparams.sensor_active_array_height = crop.c.height;
		}

		/* Get port information */
		if (cam_port->port == TEGRA_CAMERA_PORT_CSI_A)
			initparams.port = 0;
		else if (cam_port->port == TEGRA_CAMERA_PORT_CSI_B)
			initparams.port = 1;
		else
			initparams.port = -1; /* Unknown */

		/* Get phy information */
		if (cam_port->cila_used)
			initparams.cilmap |= 1 << 0;
		if (cam_port->cilb_used)
			initparams.cilmap |= 1 << 1;
		if (cam_port->cilc_used)
			initparams.cilmap |= 1 << 2;
		if (cam_port->cild_used)
			initparams.cilmap |= 1 << 3;
		if (cam_port->cile_used)
			initparams.cilmap |= 1 << 4;

		/* Some miscellaneous stuff */
		initparams.external_clock_khz = 24000; /* TBD: get clk rate */
		initparams.data_lanes = cam_port->num_lanes;
		initparams.discontinuous_clock_mode =
			cam_port->clk_noncontinuous;
		initparams.hsync_edge = cam_port->hsync_active;
		initparams.vsync_edge = cam_port->vsync_active;

		ret = copy_to_user(arg, &initparams, sizeof(initparams));
		break;
	}
	default:
		return -ENOIOCTLCMD;
	}

	return ret;
}

static struct tegra_camera_ops dummy_ops = {
	.alloc_cam	= dummy_alloc_cam,
	.init		= dummy_ops_init,
	.deinit		= dummy_ops_deinit,
	.clock_start	= dummy_clock_start,
	.clock_stop	= dummy_clock_stop,
	.activate	= dummy_activate,
	.deactivate	= dummy_deactivate,
	.port_is_valid	= dummy_port_is_valid,
	.bytes_per_line	= dummy_bytes_per_line,
	.capture_frame	= dummy_capture_frame,
	.private_ioctl	= dummy_private_ioctl,
};

static int __init dummy_init(void)
{
	tegra_camera_register_ops(&dummy_ops);
	return platform_driver_register(&tegra_camera_driver);
}

static void __exit dummy_exit(void)
{
	tegra_camera_register_ops(NULL);
	platform_driver_unregister(&tegra_camera_driver);
}

module_init(dummy_init);
module_exit(dummy_exit);

MODULE_DESCRIPTION("TEGRA SoC Camera Host SCF dummy driver");
MODULE_LICENSE("GPL v2");
