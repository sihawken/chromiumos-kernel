#ifndef _TEGRA_CAMERA_DUMMY_H_
#define _TEGRA_CAMERA_DUMMY_H_

#define VIDIOC_TEGRA_CAMERA_INITPARAMS \
	_IOR('V', BASE_VIDIOC_PRIVATE + 1, struct tegra_camera_initparams)

struct tegra_camera_initparams {
	__u32	sensor_pixel_array_width;
	__u32	sensor_pixel_array_height;
	__u32	sensor_active_array_left;
	__u32	sensor_active_array_top;
	__u32	sensor_active_array_width;
	__u32	sensor_active_array_height;
	__u8	port;
	__u8	cilmap;
	__u32	external_clock_khz;
	__u8	data_lanes;
	__u8	discontinuous_clock_mode;
	__u8	hsync_edge;
	__u8	vsync_edge;
};

#endif
