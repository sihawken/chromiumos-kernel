// SPDX-License-Identifier: GPL-2.0
/*
 * imx214.c - imx214 sensor driver
 *
 * Copyright 2018 Qtechnology A/S
 *
 * Ricardo Ribalda <ribalda@kernel.org>
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#define IMX214_DEFAULT_CLK_FREQ	24000000
#define IMX214_DEFAULT_LINK_FREQ 480000000
#define IMX214_DEFAULT_PIXEL_RATE ((IMX214_DEFAULT_LINK_FREQ * 8LL) / 10)
#define IMX214_FPS 30
#define IMX214_MBUS_CODE MEDIA_BUS_FMT_SRGGB10_1X10

#define IMX214_DATA_LANES			4
#define IMX214_SCLK					384000000LL
#define IMX214_LINK_FREQ_450MHZ		450000000ULL
#define IMX214_RGB_DEPTH			10
#define IMX214_VTS_30FPS			0x0c7a
#define IMX214_VTS_30FPS_MIN		0x0c7a
#define IMX214_VTS_MAX				0xfff0
#define IMX214_AGAIN_REG			0x0204
#define IMX214_AGAIN_MIN			0
#define IMX214_AGAIN_MAX			480
#define IMX214_AGAIN_STEP			1
#define IMX214_DGAIN_GR_REG			0x020e
#define IMX214_DGAIN_R_REG			0x0210
#define IMX214_DGAIN_B_REG			0x0212
#define IMX214_DGAIN_GB_REG			0x0214
#define IMX214_DGAIN_MIN			0x100
#define IMX214_DGAIN_MAX			0xfff
#define IMX214_DGAIN_STEP			1
#define IMX214_FLIP_REG				0x0101
#define IMX214_FLIP_H_MASK			0x1
#define IMX214_FLIP_V_MASK			0x2
#define IMX214_STRAEMING_REG		0x0100


#define sizeof_u32(__struct_name__) (sizeof(__struct_name__) / sizeof(u32))
#define sizeof_u16(__struct_name__) (sizeof(__struct_name__) / sizeof(u16))

#define USER_DESC_TO_IMGSENSOR_ENUM(DESC) \
	((DESC) - VC_STAGGER_NE + \
	IMGSENSOR_STAGGER_EXPOSURE_LE)
#define IS_HDR_STAGGER(DESC) \
	(((DESC) >= VC_STAGGER_NE) && \
	((DESC) <= VC_STAGGER_SE))

/**
 * MTK CID
 * The base for the mediatek sensor driver controls
 * We reserve 48 controls for this driver.
 */
//#define V4L2_CID_USER_MTK_SENSOR_BASE		(V4L2_CID_USER_BASE + 0x11a0)

#define V4L2_CID_MTK_ANTI_FLICKER \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 2)
#define V4L2_CID_MTK_MAX_FPS \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 14)
#define V4L2_CID_MTK_STAGGER_AE_CTRL \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 15)
#define V4L2_CID_MTK_STAGGER_INFO \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 17)
#define V4L2_CID_MTK_SENSOR_PIXEL_RATE \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 22)
#define V4L2_CID_MTK_FRAME_DESC \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 23)
#define V4L2_CID_MTK_SENSOR_STATIC_PARAM \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 24)
#define V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 28)
#define V4L2_CID_MTK_CSI_PARAM \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 29)
#define V4L2_CID_MTK_SENSOR_TEST_PATTERN_DATA \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 30)
#define V4L2_CID_MTK_SOF_TIMEOUT_VALUE \
	(V4L2_CID_USER_MTK_SENSOR_BASE + 33)

//#define V4L2_CID_VSYNC_NOTIFY \
//	(V4L2_CID_CAMERA_CLASS_BASE + 37)

struct mtk_mbus_frame_desc_entry_csi2 {
	u8 channel;
	u8 data_type;
	u8 enable;
	u16 hsize;
	u16 vsize;
	u16 user_data_desc;
};

struct mtk_mbus_frame_desc_entry {
	union {
		struct mtk_mbus_frame_desc_entry_csi2 csi2;
	} bus;
};
#define MTK_FRAME_DESC_ENTRY_MAX 8


enum mtk_mbus_frame_desc_type {
	MTK_MBUS_FRAME_DESC_TYPE_PLATFORM,
	MTK_MBUS_FRAME_DESC_TYPE_PARALLEL,
	MTK_MBUS_FRAME_DESC_TYPE_CCP2,
	MTK_MBUS_FRAME_DESC_TYPE_CSI2,
};

struct mtk_mbus_frame_desc {
	enum mtk_mbus_frame_desc_type type;
	struct mtk_mbus_frame_desc_entry entry[MTK_FRAME_DESC_ENTRY_MAX];
	unsigned short num_entries;
};

struct mtk_csi_param {
	__u8 dphy_trail;
	__u8 dphy_data_settle;
	__u8 dphy_clk_settle;
	__u8 cphy_settle;
};

struct mtk_sensor_static_param {
	__u32 scenario_id;
	__u32 fps;
	__u32 vblank;
	__u32 hblank;
	__u32 pixelrate;
	__u32 cust_pixelrate;
};

enum IMGSENSOR_STAGGER_EXPOSURE {
	IMGSENSOR_STAGGER_EXPOSURE_LE,
	IMGSENSOR_STAGGER_EXPOSURE_ME,
	IMGSENSOR_STAGGER_EXPOSURE_SE,
	IMGSENSOR_STAGGER_EXPOSURE_SSE,
	IMGSENSOR_STAGGER_EXPOSURE_SSSE,
	IMGSENSOR_STAGGER_EXPOSURE_CNT,
};

struct mtk_hdr_exposure {
	union {
		struct {
			__u32 le_exposure;
			__u32 me_exposure;
			__u32 se_exposure;
			__u32 sse_exposure;
			__u32 ssse_exposure;
		};

		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};

};

struct mtk_hdr_gain {
	union {
		struct {
			__u32 le_gain;
			__u32 me_gain;
			__u32 se_gain;
			__u32 sse_gain;
			__u32 ssse_gain;
		};

		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};

};

struct mtk_hdr_ae {
	struct mtk_hdr_exposure exposure;
	struct mtk_hdr_gain gain;
	__u32 actions;
	__u32 subsample_tags;
};

struct mtk_stagger_info {
	__u32 scenario_id;
	__u32 count;
	int order[IMGSENSOR_STAGGER_EXPOSURE_CNT];
};

enum VC_FEATURE {
	VC_NONE = 0,
	VC_MIN_NUM,
	VC_RAW_DATA = VC_MIN_NUM,
	VC_RAW_DATA_MAX,

	VC_PDAF_MIN_NUM = VC_RAW_DATA_MAX,
	VC_PDAF_STATS = VC_PDAF_MIN_NUM,
	VC_PDAF_STATS_NE,
	VC_PDAF_STATS_ME,
	VC_PDAF_STATS_SE,
	VC_PDAF_STATS_PIX_1,
	VC_PDAF_STATS_PIX_2,
	VC_PDAF_STATS_NE_PIX_1 = VC_PDAF_STATS_PIX_1,
	VC_PDAF_STATS_NE_PIX_2 = VC_PDAF_STATS_PIX_2,
	VC_PDAF_STATS_ME_PIX_1,
	VC_PDAF_STATS_ME_PIX_2,
	VC_PDAF_STATS_SE_PIX_1,
	VC_PDAF_STATS_SE_PIX_2,
	VC_PDAF_MAX_NUM,

	VC_HDR_MIN_NUM = VC_PDAF_MAX_NUM,
	VC_HDR_MVHDR = VC_HDR_MIN_NUM,
	VC_HDR_MAX_NUM,

	VC_3HDR_MIN_NUM = VC_HDR_MAX_NUM,
	VC_3HDR_EMBEDDED = VC_3HDR_MIN_NUM,
	VC_3HDR_FLICKER,
	VC_3HDR_Y,
	VC_3HDR_AE,
	VC_3HDR_MAX_NUM,
	VC_STAGGER_MIN_NUM = VC_3HDR_MAX_NUM,
	VC_STAGGER_EMBEDDED = VC_STAGGER_MIN_NUM,
	VC_STAGGER_NE,
	VC_STAGGER_ME,
	VC_STAGGER_SE,
	VC_STAGGER_MAX_NUM,

	VC_YUV_MIN_NUM = VC_STAGGER_MAX_NUM,
	VC_YUV_Y = VC_YUV_MIN_NUM,
	VC_YUV_UV,
	VC_YUV_MAX_NUM,

	VC_RAW_EXT_MIN_NUM = VC_YUV_MAX_NUM,
	VC_RAW_W_DATA = VC_RAW_EXT_MIN_NUM,
	VC_RAW_PROCESSED_DATA,
	VC_RAW_EXT_MAX_NUM,

	VC_GENERAL_DATA_MIN_NUM = VC_RAW_EXT_MAX_NUM,
	VC_GENERAL_EMBEDDED = VC_GENERAL_DATA_MIN_NUM,
	VC_GENERAL_DATA_MAX_NUM,

	VC_MAX_NUM = VC_GENERAL_DATA_MAX_NUM,
};

struct mtk_test_pattern_data {
	__u32 Channel_R;
	__u32 Channel_Gr;
	__u32 Channel_Gb;
	__u32 Channel_B;
};

static const s64 link_freq_menu_items[] = {
	IMX214_LINK_FREQ_450MHZ,
};

static const char * const imx214_supply_name[] = {
	"vdda",
	"vddd",
	"vdddo",
};

#define IMX214_NUM_SUPPLIES ARRAY_SIZE(imx214_supply_name)

struct imx214 {
	struct device *dev;
	struct clk *xclk;
	struct regmap *regmap;

	struct v4l2_subdev sd;
	struct media_pad pad;
	struct v4l2_mbus_framefmt fmt;
	struct v4l2_rect crop;

	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *unit_size;

	struct regulator_bulk_data	supplies[IMX214_NUM_SUPPLIES];

	struct gpio_desc *enable_gpio;

	/*
	 * Serialize control access, get/set format, get selection
	 * and start streaming.
	 */
	struct mutex mutex;

	bool streaming;

	struct i2c_client *client;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *hblank;
	/* Current mode */
	const struct imx214_mode *cur_mode;
};

struct reg_8 {
	u16 addr;
	u8 val;
};

enum {
	IMX214_TABLE_WAIT_MS = 0,
	IMX214_TABLE_END,
	IMX214_MAX_RETRIES,
	IMX214_WAIT_MS
};

/*From imx214_mode_tbls.h*/
static const struct reg_8 mode_4096x2304[] = {
	{0x0114, 0x03},
	{0x0220, 0x00},
	{0x0221, 0x11},
	{0x0222, 0x01},
	{0x0340, 0x0C},
	{0x0341, 0x7A},
	{0x0342, 0x13},
	{0x0343, 0x90},
	{0x0344, 0x00},
	{0x0345, 0x38},
	{0x0346, 0x01},
	{0x0347, 0x98},
	{0x0348, 0x10},
	{0x0349, 0x37},
	{0x034A, 0x0A},
	{0x034B, 0x97},
	{0x0381, 0x01},
	{0x0383, 0x01},
	{0x0385, 0x01},
	{0x0387, 0x01},
	{0x0900, 0x00},
	{0x0901, 0x00},
	{0x0902, 0x00},
	{0x3000, 0x35},
	{0x3054, 0x01},
	{0x305C, 0x11},

	{0x0112, 0x0A},
	{0x0113, 0x0A},
	{0x034C, 0x10},
	{0x034D, 0x00},
	{0x034E, 0x09},
	{0x034F, 0x00},
	{0x0401, 0x00},
	{0x0404, 0x00},
	{0x0405, 0x10},
	{0x0408, 0x00},
	{0x0409, 0x00},
	{0x040A, 0x00},
	{0x040B, 0x00},
	{0x040C, 0x10},
	{0x040D, 0x00},
	{0x040E, 0x09},
	{0x040F, 0x00},

	{0x0301, 0x05},
	{0x0303, 0x02},
	{0x0305, 0x03},
	{0x0306, 0x00},
	{0x0307, 0x96},
	{0x0309, 0x0A},
	{0x030B, 0x01},
	{0x0310, 0x00},

	{0x0820, 0x12},
	{0x0821, 0xC0},
	{0x0822, 0x00},
	{0x0823, 0x00},

	{0x3A03, 0x09},
	{0x3A04, 0x50},
	{0x3A05, 0x01},

	{0x0B06, 0x01},
	{0x30A2, 0x00},

	{0x30B4, 0x00},

	{0x3A02, 0xFF},

	{0x3011, 0x00},
	{0x3013, 0x01},

	{0x0202, 0x0C},
	{0x0203, 0x70},
	{0x0224, 0x01},
	{0x0225, 0xF4},

	{0x0204, 0x00},
	{0x0205, 0x00},
	{0x020E, 0x01},
	{0x020F, 0x00},
	{0x0210, 0x01},
	{0x0211, 0x00},
	{0x0212, 0x01},
	{0x0213, 0x00},
	{0x0214, 0x01},
	{0x0215, 0x00},
	{0x0216, 0x00},
	{0x0217, 0x00},

	{0x4170, 0x00},
	{0x4171, 0x10},
	{0x4176, 0x00},
	{0x4177, 0x3C},
	{0xAE20, 0x04},
	{0xAE21, 0x5C},

	{IMX214_TABLE_WAIT_MS, 10},
	{0x0138, 0x01},
	{IMX214_TABLE_END, 0x00}
};

static const struct reg_8 mode_1920x1080[] = {
	{0x0114, 0x03},
	{0x0220, 0x00},
	{0x0221, 0x11},
	{0x0222, 0x01},
	{0x0340, 0x0C},
	{0x0341, 0x7A},
	{0x0342, 0x13},
	{0x0343, 0x90},
	{0x0344, 0x04},
	{0x0345, 0x78},
	{0x0346, 0x03},
	{0x0347, 0xFC},
	{0x0348, 0x0B},
	{0x0349, 0xF7},
	{0x034A, 0x08},
	{0x034B, 0x33},
	{0x0381, 0x01},
	{0x0383, 0x01},
	{0x0385, 0x01},
	{0x0387, 0x01},
	{0x0900, 0x00},
	{0x0901, 0x00},
	{0x0902, 0x00},
	{0x3000, 0x35},
	{0x3054, 0x01},
	{0x305C, 0x11},

	{0x0112, 0x0A},
	{0x0113, 0x0A},
	{0x034C, 0x07},
	{0x034D, 0x80},
	{0x034E, 0x04},
	{0x034F, 0x38},
	{0x0401, 0x00},
	{0x0404, 0x00},
	{0x0405, 0x10},
	{0x0408, 0x00},
	{0x0409, 0x00},
	{0x040A, 0x00},
	{0x040B, 0x00},
	{0x040C, 0x07},
	{0x040D, 0x80},
	{0x040E, 0x04},
	{0x040F, 0x38},

	{0x0301, 0x05},
	{0x0303, 0x02},
	{0x0305, 0x03},
	{0x0306, 0x00},
	{0x0307, 0x96},
	{0x0309, 0x0A},
	{0x030B, 0x01},
	{0x0310, 0x00},

	{0x0820, 0x12},
	{0x0821, 0xC0},
	{0x0822, 0x00},
	{0x0823, 0x00},

	{0x3A03, 0x04},
	{0x3A04, 0xF8},
	{0x3A05, 0x02},

	{0x0B06, 0x01},
	{0x30A2, 0x00},

	{0x30B4, 0x00},

	{0x3A02, 0xFF},

	{0x3011, 0x00},
	{0x3013, 0x01},

	{0x0202, 0x0C},
	{0x0203, 0x70},
	{0x0224, 0x01},
	{0x0225, 0xF4},

	{0x0204, 0x00},
	{0x0205, 0x00},
	{0x020E, 0x01},
	{0x020F, 0x00},
	{0x0210, 0x01},
	{0x0211, 0x00},
	{0x0212, 0x01},
	{0x0213, 0x00},
	{0x0214, 0x01},
	{0x0215, 0x00},
	{0x0216, 0x00},
	{0x0217, 0x00},

	{0x4170, 0x00},
	{0x4171, 0x10},
	{0x4176, 0x00},
	{0x4177, 0x3C},
	{0xAE20, 0x04},
	{0xAE21, 0x5C},

	{IMX214_TABLE_WAIT_MS, 10},
	{0x0138, 0x01},
	{IMX214_TABLE_END, 0x00}
};

static const struct reg_8 mode_table_common[] = {
	/* software reset */

	/* software standby settings */
	{0x0100, 0x00},

	/* ATR setting */
	{0x9300, 0x02},

	/* external clock setting */
	{0x0136, 0x18},
	{0x0137, 0x00},

	/* global setting */
	/* basic config */
	{0x0101, 0x00},
	{0x0105, 0x01},
	{0x0106, 0x01},
	{0x4550, 0x02},
	{0x4601, 0x00},
	{0x4642, 0x05},
	{0x6227, 0x11},
	{0x6276, 0x00},
	{0x900E, 0x06},
	{0xA802, 0x90},
	{0xA803, 0x11},
	{0xA804, 0x62},
	{0xA805, 0x77},
	{0xA806, 0xAE},
	{0xA807, 0x34},
	{0xA808, 0xAE},
	{0xA809, 0x35},
	{0xA80A, 0x62},
	{0xA80B, 0x83},
	{0xAE33, 0x00},

	/* analog setting */
	{0x4174, 0x00},
	{0x4175, 0x11},
	{0x4612, 0x29},
	{0x461B, 0x12},
	{0x461F, 0x06},
	{0x4635, 0x07},
	{0x4637, 0x30},
	{0x463F, 0x18},
	{0x4641, 0x0D},
	{0x465B, 0x12},
	{0x465F, 0x11},
	{0x4663, 0x11},
	{0x4667, 0x0F},
	{0x466F, 0x0F},
	{0x470E, 0x09},
	{0x4909, 0xAB},
	{0x490B, 0x95},
	{0x4915, 0x5D},
	{0x4A5F, 0xFF},
	{0x4A61, 0xFF},
	{0x4A73, 0x62},
	{0x4A85, 0x00},
	{0x4A87, 0xFF},

	/* embedded data */
	{0x5041, 0x04},
	{0x583C, 0x04},
	{0x620E, 0x04},
	{0x6EB2, 0x01},
	{0x6EB3, 0x00},
	{0x9300, 0x02},

	/* imagequality */
	/* HDR setting */
	{0x3001, 0x07},
	{0x6D12, 0x3F},
	{0x6D13, 0xFF},
	{0x9344, 0x03},
	{0x9706, 0x10},
	{0x9707, 0x03},
	{0x9708, 0x03},
	{0x9E04, 0x01},
	{0x9E05, 0x00},
	{0x9E0C, 0x01},
	{0x9E0D, 0x02},
	{0x9E24, 0x00},
	{0x9E25, 0x8C},
	{0x9E26, 0x00},
	{0x9E27, 0x94},
	{0x9E28, 0x00},
	{0x9E29, 0x96},

	/* CNR parameter setting */
	{0x69DB, 0x01},

	/* Moire reduction */
	{0x6957, 0x01},

	/* image enhancement */
	{0x6987, 0x17},
	{0x698A, 0x03},
	{0x698B, 0x03},

	/* white balanace */
	{0x0B8E, 0x01},
	{0x0B8F, 0x00},
	{0x0B90, 0x01},
	{0x0B91, 0x00},
	{0x0B92, 0x01},
	{0x0B93, 0x00},
	{0x0B94, 0x01},
	{0x0B95, 0x00},

	/* ATR setting */
	{0x6E50, 0x00},
	{0x6E51, 0x32},
	{0x9340, 0x00},
	{0x9341, 0x3C},
	{0x9342, 0x03},
	{0x9343, 0xFF},
	{IMX214_TABLE_END, 0x00}
};

/*
 * Declare modes in order, from biggest
 * to smallest height.
 */
static const struct imx214_mode {
	u32 width;
	u32 height;
	const struct reg_8 *reg_table;

	u32 hts; /* Horizontal timining size */
	u32 vts_def; /* Default vertical timining size */
	u32 vts_min; /* Min vertical timining size */
	u32 link_freq_index; /* Link frequency needed for this resolution */
	u32 mipi_pixel_rate;
	u32 max_framerate;
} imx214_modes[] = {
	{
		.width = 4096,
		.height = 2304,
		.reg_table = mode_4096x2304,

		.hts = 5008,
		.vts_def = IMX214_VTS_30FPS,
		.vts_min = IMX214_VTS_30FPS_MIN,
		.link_freq_index = IMX214_DEFAULT_LINK_FREQ,
		.mipi_pixel_rate = IMX214_DEFAULT_PIXEL_RATE,
		.max_framerate = 300,
	},
	{
		.width = 1920,
		.height = 1080,
		.reg_table = mode_1920x1080,

		.hts = 5008,
		.vts_def = IMX214_VTS_30FPS,
		.vts_min = IMX214_VTS_30FPS_MIN,
		.link_freq_index = IMX214_DEFAULT_LINK_FREQ,
		.mipi_pixel_rate = IMX214_DEFAULT_PIXEL_RATE,
		.max_framerate = 300,
	},
};

static struct mtk_mbus_frame_desc_entry frame_desc_prev[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 4096,
			.vsize = 2304,
		},
	},
};

static u64 to_pixels_per_line(u32 hts)
{
	u64 ppl = hts * IMX214_DEFAULT_PIXEL_RATE;

	do_div(ppl, IMX214_SCLK);

	return ppl;
}

static int get_frame_desc(int scenario_id, struct mtk_mbus_frame_desc *fd)
{
	fd->type = MTK_MBUS_FRAME_DESC_TYPE_CSI2;
	fd->num_entries = ARRAY_SIZE(frame_desc_prev);
	memcpy(fd->entry, frame_desc_prev, sizeof(frame_desc_prev));

	return 0;
}

static int get_static_params(struct imx214 *imx214, int scenario_id,
	struct mtk_sensor_static_param *info)
{
	info->scenario_id = scenario_id;
	info->fps = imx214->cur_mode->max_framerate / 10;
	info->vblank = imx214->cur_mode->vts_def - imx214->cur_mode->height;
	info->hblank = to_pixels_per_line(imx214->cur_mode->hts) - imx214->cur_mode->width;

	if (info->hblank < 1)
		info->hblank = 1;

	info->pixelrate = imx214->cur_mode->mipi_pixel_rate;
	info->cust_pixelrate = IMX214_DEFAULT_PIXEL_RATE;

	return 0;
}

static int g_stagger_info(int scenario, struct mtk_stagger_info *info)
{
	int ret = 0;
	struct mtk_mbus_frame_desc fd;
	int hdr_cnt = 0;
	unsigned int i = 0;

	if (!info)
		return 0;

	ret = get_frame_desc(scenario, &fd);

	if (!ret) {
		for (i = 0; i < fd.num_entries; ++i) {
			u16 udd =
				fd.entry[i].bus.csi2.user_data_desc;

			if (IS_HDR_STAGGER(udd)) {
				hdr_cnt++;
				info->order[i] = USER_DESC_TO_IMGSENSOR_ENUM(udd);
			}
		}
	}

	info->count = hdr_cnt;
	return ret;
}




static int imx214_read_reg(struct imx214 *imx214, u16 reg, u16 len, void *val)
{
	return regmap_bulk_read(imx214->regmap, reg, val, len);

}

static int imx214_identify_module(struct imx214 *imx214)
{
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);
	int ret;
	u32 val;

	ret = imx214_read_reg(imx214, 0x0016, 2, &val);
	if (ret) {
		dev_err(&client->dev, "read sensor_id failed: %d\n", ret);
		return ret;
	}

	val = ((val & 0xff) << 8) | ((val & 0xff00) >> 8);
	if (val != 0x0214) {
		dev_err(&client->dev, "chip id mismatch: %x!=%x\n",
			0x0214, val);
		return -ENXIO;
	}
	dev_info(&client->dev, "sensor_id: 0x%04x\n", val);

	return 0;
}

static inline struct imx214 *to_imx214(struct v4l2_subdev *sd)
{
	return container_of(sd, struct imx214, sd);
}

static int __maybe_unused imx214_power_on(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx214 *imx214 = to_imx214(sd);
	int ret;

	ret = regulator_bulk_enable(IMX214_NUM_SUPPLIES, imx214->supplies);
	if (ret < 0) {
		dev_err(imx214->dev, "failed to enable regulators: %d\n", ret);
		return ret;
	}

	usleep_range(2000, 3000);

	ret = clk_prepare_enable(imx214->xclk);
	if (ret < 0) {
		regulator_bulk_disable(IMX214_NUM_SUPPLIES, imx214->supplies);
		dev_err(imx214->dev, "clk prepare enable failed\n");
		return ret;
	}

	gpiod_set_value_cansleep(imx214->enable_gpio, 1);
	usleep_range(12000, 15000);

	return 0;
}

static int __maybe_unused imx214_power_off(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx214 *imx214 = to_imx214(sd);

	gpiod_set_value_cansleep(imx214->enable_gpio, 0);

	clk_disable_unprepare(imx214->xclk);

	regulator_bulk_disable(IMX214_NUM_SUPPLIES, imx214->supplies);
	usleep_range(10, 20);

	return 0;
}

static int imx214_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *sd_state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index > 0)
		return -EINVAL;

	code->code = IMX214_MBUS_CODE;

	return 0;
}

static int imx214_enum_frame_size(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *sd_state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->code != IMX214_MBUS_CODE)
		return -EINVAL;

	if (fse->index >= ARRAY_SIZE(imx214_modes))
		return -EINVAL;

	fse->min_width = fse->max_width = imx214_modes[fse->index].width;
	fse->min_height = fse->max_height = imx214_modes[fse->index].height;

	return 0;
}

#ifdef CONFIG_VIDEO_ADV_DEBUG
static int imx214_s_register(struct v4l2_subdev *subdev,
			     const struct v4l2_dbg_register *reg)
{
	struct imx214 *imx214 = container_of(subdev, struct imx214, sd);

	return regmap_write(imx214->regmap, reg->reg, reg->val);
}

static int imx214_g_register(struct v4l2_subdev *subdev,
			     struct v4l2_dbg_register *reg)
{
	struct imx214 *imx214 = container_of(subdev, struct imx214, sd);
	unsigned int aux;
	int ret;

	reg->size = 1;
	ret = regmap_read(imx214->regmap, reg->reg, &aux);
	reg->val = aux;

	return ret;
}
#endif

static const struct v4l2_subdev_core_ops imx214_core_ops = {
#ifdef CONFIG_VIDEO_ADV_DEBUG
	.g_register = imx214_g_register,
	.s_register = imx214_s_register,
#endif
};

static struct v4l2_mbus_framefmt *
__imx214_get_pad_format(struct imx214 *imx214,
			struct v4l2_subdev_state *sd_state,
			unsigned int pad,
			enum v4l2_subdev_format_whence which)
{
	switch (which) {
	case V4L2_SUBDEV_FORMAT_TRY:
		return v4l2_subdev_get_try_format(&imx214->sd, sd_state, pad);
	case V4L2_SUBDEV_FORMAT_ACTIVE:
		return &imx214->fmt;
	default:
		return NULL;
	}
}

static int imx214_get_format(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *sd_state,
			     struct v4l2_subdev_format *format)
{
	struct imx214 *imx214 = to_imx214(sd);

	mutex_lock(&imx214->mutex);
	format->format = *__imx214_get_pad_format(imx214, sd_state,
						  format->pad,
						  format->which);
	mutex_unlock(&imx214->mutex);

	return 0;
}

static struct v4l2_rect *
__imx214_get_pad_crop(struct imx214 *imx214,
		      struct v4l2_subdev_state *sd_state,
		      unsigned int pad, enum v4l2_subdev_format_whence which)
{
	switch (which) {
	case V4L2_SUBDEV_FORMAT_TRY:
		return v4l2_subdev_get_try_crop(&imx214->sd, sd_state, pad);
	case V4L2_SUBDEV_FORMAT_ACTIVE:
		return &imx214->crop;
	default:
		return NULL;
	}
}

static int imx214_set_format(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *sd_state,
			     struct v4l2_subdev_format *format)
{
	struct imx214 *imx214 = to_imx214(sd);
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);
	struct device *dev = &client->dev;
	struct v4l2_mbus_framefmt *__format;
	struct v4l2_rect *__crop;
	const struct imx214_mode *mode;

	mutex_lock(&imx214->mutex);

	format->format.width = 4096;
	format->format.height = 2304;

	dev_info(dev, "---- %s, format(W x H:%d x %d)  +",
		__func__,format->format.width,format->format.height);

	__crop = __imx214_get_pad_crop(imx214, sd_state, format->pad,
				       format->which);

	mode = v4l2_find_nearest_size(imx214_modes,
				      ARRAY_SIZE(imx214_modes), width, height,
				      format->format.width,
				      format->format.height);

	dev_info(dev, "----nearest mode(W x H:%d x %d)",
		mode->width, mode->height);

	__crop->width = mode->width;
	__crop->height = mode->height;

	__format = __imx214_get_pad_format(imx214, sd_state, format->pad,
					   format->which);
	__format->width = __crop->width;
	__format->height = __crop->height;
	__format->code = IMX214_MBUS_CODE;
	__format->field = V4L2_FIELD_NONE;
	__format->colorspace = V4L2_COLORSPACE_SRGB;
	__format->ycbcr_enc = V4L2_MAP_YCBCR_ENC_DEFAULT(__format->colorspace);
	__format->quantization = V4L2_MAP_QUANTIZATION_DEFAULT(true,
				__format->colorspace, __format->ycbcr_enc);
	__format->xfer_func = V4L2_MAP_XFER_FUNC_DEFAULT(__format->colorspace);

	format->format = *__format;

	imx214->cur_mode = mode;

	mutex_unlock(&imx214->mutex);

	return 0;
}

static int imx214_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *sd_state,
				struct v4l2_subdev_selection *sel)
{
	struct imx214 *imx214 = to_imx214(sd);

	if (sel->target != V4L2_SEL_TGT_CROP)
		return -EINVAL;

	mutex_lock(&imx214->mutex);
	sel->r = *__imx214_get_pad_crop(imx214, sd_state, sel->pad,
					sel->which);
	mutex_unlock(&imx214->mutex);
	return 0;
}

static int imx214_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *sd_state)
{
	struct v4l2_subdev_format fmt = { };

	fmt.which = sd_state ? V4L2_SUBDEV_FORMAT_TRY : V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.format.width = imx214_modes[0].width;
	fmt.format.height = imx214_modes[0].height;

	imx214_set_format(subdev, sd_state, &fmt);

	return 0;
}

static int set_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct imx214 *imx214 = container_of(ctrl->handler, struct imx214, ctrls);
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);

	switch (ctrl->id) {
	/*
	 * The MTK_CID_xxx below are not necessary to implement, but they should return 0
	 * to avoid middle-ware execute error flow.
	 */
	case V4L2_CID_MTK_SENSOR_TEST_PATTERN_DATA:
	case V4L2_CID_MTK_ANTI_FLICKER:
	case V4L2_CID_MTK_MAX_FPS:
	case V4L2_CID_MTK_STAGGER_AE_CTRL:
	case V4L2_CID_MTK_STAGGER_INFO:
	case V4L2_CID_MTK_SENSOR_STATIC_PARAM:
	case V4L2_CID_VSYNC_NOTIFY:
		dev_dbg(&client->dev, "[imx214] set ext_ctrl CMD: 0x%x (%s : %d)\n",
		  ctrl->id, __func__, __LINE__);
		ret = 0;
		break;

	default:
		dev_dbg(&client->dev, "[imx214] un-handle CMD: 0x%x (%s : %d)\n",
		  ctrl->id, __func__, __LINE__);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static int imx214_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx214 *imx214 = container_of(ctrl->handler,
					     struct imx214, ctrls);
	u8 vals[2];
	int ret = 0;
	s64 exposure_max;
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);

	if (ctrl->id == V4L2_CID_VBLANK) {
		/* Update max exposure while meeting expected vblanking */
		exposure_max = imx214->cur_mode->height + ctrl->val - 10;
		__v4l2_ctrl_modify_range(imx214->exposure,
					 imx214->exposure->minimum,
					 exposure_max, imx214->exposure->step,
					 exposure_max);
	}

	/*
	 * Applying V4L2 control value only happens
	 * when power is up for streaming
	 */
	if (!pm_runtime_get_if_in_use(imx214->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		vals[1] = ctrl->val;
		vals[0] = ctrl->val >> 8;
		ret = regmap_bulk_write(imx214->regmap, 0x202, vals, 2);
		if (ret < 0)
			dev_err(imx214->dev, "Error %d\n", ret);
		ret = 0;
		break;

	case V4L2_CID_ANALOGUE_GAIN:
		vals[1] = ctrl->val;
		vals[0] = (ctrl->val >> 8) & 0x1;
		ret = regmap_bulk_write(imx214->regmap, IMX214_AGAIN_REG, vals, 2);
		if (ret < 0)
			dev_err(imx214->dev, "Error %d\n", ret);
		ret = 0;
		break;

	case V4L2_CID_DIGITAL_GAIN:
		vals[1] = ctrl->val;
		vals[0] = (ctrl->val >> 8) & 0xF;
		ret = regmap_bulk_write(imx214->regmap, IMX214_DGAIN_GR_REG, vals, 2);
		if (ret < 0) {
			dev_err(imx214->dev, "Error %d\n", ret);
			break;
		}
		ret = regmap_bulk_write(imx214->regmap, IMX214_DGAIN_R_REG, vals, 2);
		if (ret < 0) {
			dev_err(imx214->dev, "Error %d\n", ret);
			break;
		}
		ret = regmap_bulk_write(imx214->regmap, IMX214_DGAIN_B_REG, vals, 2);
		if (ret < 0) {
			dev_err(imx214->dev, "Error %d\n", ret);
			break;
		}
		ret = regmap_bulk_write(imx214->regmap, IMX214_DGAIN_GB_REG, vals, 2);
		if (ret < 0) {
			dev_err(imx214->dev, "Error %d\n", ret);
			break;
		}
		break;

	case V4L2_CID_VBLANK:
		vals[1] = ctrl->val;
		vals[0] = ctrl->val >> 8;
		ret = regmap_bulk_write(imx214->regmap, 0x340, vals, 2);
		if (ret < 0)
			dev_err(imx214->dev, "Error %d\n", ret);
		ret = 0;
		break;

	case V4L2_CID_HFLIP:
		ret = imx214_read_reg(imx214, IMX214_FLIP_REG, 1, vals);
		if (ret) {
			dev_err(&client->dev, "read hflip register failed: %d\n", ret);
			break;
		}
		vals[0] = (ctrl->val) ? (vals[0] | IMX214_FLIP_H_MASK)
		  : (vals[0] & ~IMX214_FLIP_H_MASK);
		ret = regmap_bulk_write(imx214->regmap, IMX214_FLIP_REG, vals, 1);
		if (ret < 0)
			dev_err(imx214->dev, "Error %d\n", ret);
		break;

	case V4L2_CID_VFLIP:
		ret = imx214_read_reg(imx214, IMX214_FLIP_REG, 1, &vals);
		if (ret) {
			dev_err(&client->dev, "read vflip register failed: %d\n", ret);
			break;
		}
		vals[0] = (ctrl->val) ? (vals[0] | IMX214_FLIP_V_MASK)
		  : (vals[0] & ~IMX214_FLIP_V_MASK);
		ret = regmap_bulk_write(imx214->regmap, IMX214_FLIP_REG, vals, 1);
		if (ret < 0)
			dev_err(imx214->dev, "Error %d\n", ret);
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = 0;
		break;

	default:
		ret = set_ext_ctrl(ctrl);
		break;
	}

	pm_runtime_put(imx214->dev);

	return ret;
}

static int get_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct imx214 *imx214 = container_of(ctrl->handler, struct imx214, ctrls);
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);

	dev_info(&client->dev, "---- %s, CMD:0x%x\n", __func__, ctrl->id);
	switch (ctrl->id) {
	case V4L2_CID_MTK_SOF_TIMEOUT_VALUE:
		if (ctrl->val < (10000000 / imx214->cur_mode->max_framerate))
			ctrl->val = 10000000 / imx214->cur_mode->max_framerate;

		dev_info(&client->dev, "---- V4L2_CID_MTK_SOF_TIMEOUT_VALUE:%d\n", ctrl->val);
		break;

	case V4L2_CID_MTK_STAGGER_INFO:
	{
		struct mtk_stagger_info *info = ctrl->p_new.p;
		u32 scenario_id = 0;

		g_stagger_info(scenario_id, info);
	}
		break;

	case V4L2_CID_VBLANK:
		dev_info(&client->dev, "---- V4L2_CID_VBLANK:0x%x\n", V4L2_CID_VBLANK);
		ctrl->val = imx214->cur_mode->vts_def - imx214->cur_mode->height;
		break;

	case V4L2_CID_HBLANK:
		dev_info(&client->dev, "---- V4L2_CID_HBLANK:0x%x\n", V4L2_CID_HBLANK);
		ctrl->val = to_pixels_per_line(imx214->cur_mode->hts) - imx214->cur_mode->width;
		if (ctrl->val < 1)
			ctrl->val = 1;
		break;


	case V4L2_CID_MTK_FRAME_DESC:
	{
		struct mtk_mbus_frame_desc *fd = ctrl->p_new.p;

		dev_info(&client->dev, "---- V4L2_CID_MTK_FRAME_DESC:0x%x\n",
		  V4L2_CID_MTK_FRAME_DESC);
		get_frame_desc(0, fd);
	}
		break;

	case V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE:
		dev_info(&client->dev, "---- V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE:0x%x\n",
		  V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE);
		ctrl->val = imx214->cur_mode->mipi_pixel_rate;
		break;

	case V4L2_CID_MTK_SENSOR_PIXEL_RATE:
		dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_PIXEL_RATE:0x%x\n",
		  V4L2_CID_MTK_SENSOR_PIXEL_RATE);
		dev_dbg(&client->dev, "----mipi_pixel_rate: %d\n",
		  imx214->cur_mode->mipi_pixel_rate);
		ctrl->val = imx214->cur_mode->mipi_pixel_rate;
		break;

	case V4L2_CID_MTK_SENSOR_STATIC_PARAM:
	{
		struct mtk_sensor_static_param *info = ctrl->p_new.p;
		u32 scenario_id = 0;

		dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_STATIC_PARAM:0x%x\n",
		  V4L2_CID_MTK_SENSOR_STATIC_PARAM);
		get_static_params(imx214, scenario_id, info);
		dev_info(&client->dev,
		  "[scenario %d]:fps: %d vb: %d hb: %d pixelrate: %d cust_pixel_rate: %d\n",
            info->scenario_id, info->fps, info->vblank,
            info->hblank, info->pixelrate, info->cust_pixelrate);
	}
		break;

	/*
	 * The MTK_CID_xxx below are not necessary to implement, but they should return 0
	 * to avoid middle-ware execute error flow.
	 */
	case V4L2_CID_MTK_CSI_PARAM:
		dev_info(&client->dev, "---- V4L2_CID_MTK_CSI_PARAM\n");
		break;

	case V4L2_CID_MTK_MAX_FPS:
		dev_info(&client->dev, "---- V4L2_CID_MTK_MAX_FPS\n");
		break;

	case V4L2_CID_MTK_ANTI_FLICKER:
		dev_info(&client->dev, "---- V4L2_CID_MTK_ANTI_FLICKER\n");
		break;

	case V4L2_CID_VSYNC_NOTIFY:
		dev_info(&client->dev, "---- V4L2_CID_VSYNC_NOTIFY\n");
		break;

	case V4L2_CID_MTK_STAGGER_AE_CTRL:
		dev_info(&client->dev, "---- V4L2_CID_MTK_STAGGER_AE_CTRL\n");
		break;

	default:
		dev_info(&client->dev, "[imx214] %s, un-support CMD: 0x%x\n", __func__, ctrl->id);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static int imx214_g_volatile_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;

	switch (ctrl->id) {
	default:
		ret = get_ext_ctrl(ctrl);
		break;
	}

	return ret;
}

static int try_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct imx214 *imx214 = container_of(ctrl->handler, struct imx214, ctrls);
	struct i2c_client *client = v4l2_get_subdevdata(&imx214->sd);

	switch (ctrl->id) {
	/*
	 * The MTK_CID_xxx below are not necessary to implement, but they should return 0
	 * to avoid middle-ware execute error flow.
	 */
	case V4L2_CID_TEST_PATTERN:
	case V4L2_CID_MTK_SENSOR_TEST_PATTERN_DATA:
	case V4L2_CID_MTK_ANTI_FLICKER:
	case V4L2_CID_MTK_MAX_FPS:
	case V4L2_CID_MTK_STAGGER_AE_CTRL:
	case V4L2_CID_MTK_STAGGER_INFO:
	case V4L2_CID_VSYNC_NOTIFY:
		dev_info(&client->dev, "[imx214] try ext_ctrl CMD: 0x%x (%s : %d)\n",
		  ctrl->id, __func__, __LINE__);
		ret = 0;
		break;

	case V4L2_CID_MTK_SENSOR_STATIC_PARAM:
		dev_info(&client->dev, "[imx214] try ext_ctrl CMD: 0x%x (%s : %d)\n",
		  ctrl->id, __func__, __LINE__);
		get_ext_ctrl(ctrl);
		ret = 0;
		break;

	default:
		dev_dbg(&client->dev, "[imx214] un-handle CMD: 0x%x (%s : %d)\n",
		  ctrl->id, __func__, __LINE__);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static int imx214_try_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;

	switch (ctrl->id) {
	default:
		ret = try_ext_ctrl(ctrl);
		break;
	}

	return ret;
}


const struct v4l2_ctrl_ops imx214_ctrl_ops = {
	.g_volatile_ctrl = imx214_g_volatile_ctrl,
	.try_ctrl = imx214_try_ctrl,
	.s_ctrl = imx214_set_ctrl,
};

static const struct v4l2_ctrl_config cfg_mtkcam_pixel_rate = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_PIXEL_RATE,
	.name = "pixel rate",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_mtkcam_cust_pixel_rate = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE,
	.name = "customized pixel rate",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static struct v4l2_ctrl_config cfg_fd_ctrl = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_FRAME_DESC,
	.name = "frame_des_ctrl",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_mbus_frame_desc)},
};

static struct v4l2_ctrl_config cfg_csi_param_ctrl = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_CSI_PARAM,
	.name = "mtk_csi_param",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_csi_param)},
};

static const struct v4l2_ctrl_config cfg_static_param = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_STATIC_PARAM,
	.name = "static param by scenario",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_sensor_static_param)},
};

static struct v4l2_ctrl_config cfg_ae_ctrl = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_STAGGER_AE_CTRL,
	.name = "ae_ctrl",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_hdr_ae)},
};

static const struct v4l2_ctrl_config cfg_mtkcam_sof_timeout_value = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_SOF_TIMEOUT_VALUE,
	.name = "sof timeout value",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_stagger_info = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_STAGGER_INFO,
	.name = "stagger info",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_stagger_info)},
};

static const struct v4l2_ctrl_config cfg_max_fps = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_MAX_FPS,
	.name = "max_fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_anti_flicker = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_ANTI_FLICKER,
	.name = "anti_flicker",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.max = 1,
	.step = 1,
};


static const struct v4l2_ctrl_config cfg_vsync_notify = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_VSYNC_NOTIFY,
	.name = "vsync_notify",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_test_pattern_data = {
	.ops = &imx214_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_TEST_PATTERN_DATA,
	.name = "test_pattern_data",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_test_pattern_data)},
};

static int imx214_init_ext_controls(struct v4l2_ctrl_handler *ctrl_hdlr)
{
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_fd_ctrl, NULL);

	/* pixel rate for try control*/
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_pixel_rate, NULL);

	/* pixel rate for special output timing*/
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_cust_pixel_rate, NULL);

	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_csi_param_ctrl, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_static_param, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_max_fps, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_test_pattern_data, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_vsync_notify, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_anti_flicker, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_stagger_info, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_sof_timeout_value, NULL);
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_ae_ctrl, NULL);
	return 0;
}


#define MAX_CMD 4
static int imx214_write_table(struct imx214 *imx214,
			      const struct reg_8 table[])
{
	u8 vals[MAX_CMD];
	int i;
	int ret;

	for (; table->addr != IMX214_TABLE_END ; table++) {
		if (table->addr == IMX214_TABLE_WAIT_MS) {
			usleep_range(table->val * 1000,
				     table->val * 1000 + 500);
			continue;
		}

		for (i = 0; i < MAX_CMD; i++) {
			if (table[i].addr != (table[0].addr + i))
				break;
			vals[i] = table[i].val;
		}

		ret = regmap_bulk_write(imx214->regmap, table->addr, vals, i);

		if (ret) {
			dev_err(imx214->dev, "write_table error: %d\n", ret);
			return ret;
		}

		table += i - 1;
	}

	return 0;
}

static int imx214_start_streaming(struct imx214 *imx214)
{
	const struct imx214_mode *mode;
	int ret;
	u8 vals = 0;

	dev_info(imx214->dev, "%s ++\n", __func__);

	mutex_lock(&imx214->mutex);
	ret = imx214_write_table(imx214, mode_table_common);
	if (ret < 0) {
		dev_err(imx214->dev, "could not sent common table %d\n", ret);
		goto error;
	}

	mode = v4l2_find_nearest_size(imx214_modes,
				ARRAY_SIZE(imx214_modes), width, height,
				imx214->fmt.width, imx214->fmt.height);

	dev_info(imx214->dev, "----write regtbl: mode(W x H:%d x %d)",
		mode->width, mode->height);
	ret = imx214_write_table(imx214, mode->reg_table);
	if (ret < 0) {
		dev_err(imx214->dev, "could not sent mode table %d\n", ret);
		goto error;
	}
	ret = __v4l2_ctrl_handler_setup(&imx214->ctrls);
	if (ret < 0) {
		dev_err(imx214->dev, "could not sync v4l2 controls\n");
		goto error;
	}
	ret = regmap_write(imx214->regmap, IMX214_STRAEMING_REG, 1);
	if (ret < 0) {
		dev_err(imx214->dev, "could not sent start table %d\n", ret);
		goto error;
	}

	ret = imx214_read_reg(imx214, IMX214_STRAEMING_REG, 1, &vals);
	if (ret) {
		dev_err(imx214->dev, "read STRAEMING_REG register failed: %d\n", ret);
	}
	dev_info(imx214->dev, "---- stream: %d --\n", vals);

	mutex_unlock(&imx214->mutex);

	dev_info(imx214->dev, "%s --\n", __func__);

	return 0;

error:
	mutex_unlock(&imx214->mutex);
	return ret;
}

static int imx214_stop_streaming(struct imx214 *imx214)
{
	int ret;
	u8 vals = 0;

	dev_info(imx214->dev, "%s ++\n", __func__);

	ret = regmap_write(imx214->regmap, 0x100, 0);
	if (ret < 0)
		dev_err(imx214->dev, "could not sent stop table %d\n", ret);

	ret = imx214_read_reg(imx214, IMX214_STRAEMING_REG, 1, &vals);
	if (ret) {
		dev_err(imx214->dev, "read STRAEMING_REG register failed: %d\n", ret);
	}
	dev_info(imx214->dev, "---- stream: %d --\n", vals);

	dev_info(imx214->dev, "%s --\n", __func__);

	return ret;
}

static int imx214_s_stream(struct v4l2_subdev *subdev, int enable)
{
	struct imx214 *imx214 = to_imx214(subdev);
	int ret;

	if (imx214->streaming == enable)
		return 0;

	if (enable) {
		ret = pm_runtime_resume_and_get(imx214->dev);
		if (ret < 0)
			return ret;

		ret = imx214_start_streaming(imx214);
		if (ret < 0)
			goto err_rpm_put;
	} else {
		ret = imx214_stop_streaming(imx214);
		if (ret < 0)
			goto err_rpm_put;
		pm_runtime_put(imx214->dev);
	}

	imx214->streaming = enable;
	return 0;

err_rpm_put:
	pm_runtime_put(imx214->dev);
	return ret;
}

static int imx214_g_mbus_config(struct v4l2_subdev *sd, unsigned int pad,
		struct v4l2_mbus_config *config)
{
	config->type = V4L2_MBUS_CSI2_DPHY;
	config->flags = V4L2_MBUS_CSI2_4_LANE;

	return 0;
}

static int imx214_g_frame_interval(struct v4l2_subdev *subdev,
				   struct v4l2_subdev_frame_interval *fival)
{
	fival->interval.numerator = 1;
	fival->interval.denominator = IMX214_FPS;

	return 0;
}

static int imx214_enum_frame_interval(struct v4l2_subdev *subdev,
				struct v4l2_subdev_state *sd_state,
				struct v4l2_subdev_frame_interval_enum *fie)
{
	const struct imx214_mode *mode;

	if (fie->index != 0)
		return -EINVAL;

	mode = v4l2_find_nearest_size(imx214_modes,
				ARRAY_SIZE(imx214_modes), width, height,
				fie->width, fie->height);

	fie->code = IMX214_MBUS_CODE;
	fie->width = mode->width;
	fie->height = mode->height;
	fie->interval.numerator = 1;
	fie->interval.denominator = IMX214_FPS;

	return 0;
}

static const struct v4l2_subdev_video_ops imx214_video_ops = {
	.s_stream = imx214_s_stream,
	.g_frame_interval = imx214_g_frame_interval,
	.s_frame_interval = imx214_g_frame_interval,
};

static const struct v4l2_subdev_pad_ops imx214_subdev_pad_ops = {
	.enum_mbus_code = imx214_enum_mbus_code,
	.enum_frame_size = imx214_enum_frame_size,
	.enum_frame_interval = imx214_enum_frame_interval,
	.get_fmt = imx214_get_format,
	.set_fmt = imx214_set_format,
	.get_selection = imx214_get_selection,
	.init_cfg = imx214_entity_init_cfg,
	.get_mbus_config = imx214_g_mbus_config,
};

static const struct v4l2_subdev_ops imx214_subdev_ops = {
	.core = &imx214_core_ops,
	.video = &imx214_video_ops,
	.pad = &imx214_subdev_pad_ops,
};

static const struct regmap_config sensor_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

static int imx214_get_regulators(struct device *dev, struct imx214 *imx214)
{
	unsigned int i;

	for (i = 0; i < IMX214_NUM_SUPPLIES; i++)
		imx214->supplies[i].supply = imx214_supply_name[i];

	return devm_regulator_bulk_get(dev, IMX214_NUM_SUPPLIES,
				       imx214->supplies);
}

static int imx214_parse_fwnode(struct device *dev)
{
	struct fwnode_handle *endpoint;
	struct v4l2_fwnode_endpoint bus_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	unsigned int i;
	int ret;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!endpoint) {
		dev_err(dev, "endpoint node not found\n");
		return -EINVAL;
	}

	ret = v4l2_fwnode_endpoint_alloc_parse(endpoint, &bus_cfg);
	if (ret) {
		dev_err(dev, "parsing endpoint node failed\n");
		goto done;
	}

	for (i = 0; i < bus_cfg.nr_of_link_frequencies; i++)
		if (bus_cfg.link_frequencies[i] == IMX214_DEFAULT_LINK_FREQ)
			break;

	if (i == bus_cfg.nr_of_link_frequencies) {
		dev_err(dev, "link-frequencies %d not supported, Please review your DT\n",
			IMX214_DEFAULT_LINK_FREQ);
		ret = -EINVAL;
		goto done;
	}

done:
	v4l2_fwnode_endpoint_free(&bus_cfg);
	fwnode_handle_put(endpoint);
	return ret;
}

static int __maybe_unused imx214_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx214 *imx214 = to_imx214(sd);

	if (imx214->streaming)
		imx214_stop_streaming(imx214);

	return 0;
}

static int __maybe_unused imx214_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx214 *imx214 = to_imx214(sd);
	int ret;

	if (imx214->streaming) {
		ret = imx214_start_streaming(imx214);
		if (ret)
			goto error;
	}

	return 0;

error:
	imx214_stop_streaming(imx214);
	imx214->streaming = 0;
	return ret;
}

static int imx214_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct imx214 *imx214;
	static const s64 link_freq[] = {
		IMX214_DEFAULT_LINK_FREQ,
	};
	static const struct v4l2_area unit_size = {
		.width = 1120,
		.height = 1120,
	};
	int ret;
	u64 h_blank;

    dev_info(dev, "--- %s +", __func__);

	ret = imx214_parse_fwnode(dev);
	if (ret)
		return ret;

	imx214 = devm_kzalloc(dev, sizeof(*imx214), GFP_KERNEL);
	if (!imx214)
		return -ENOMEM;

	imx214->dev = dev;

	imx214->xclk = devm_clk_get(dev, NULL);
	if (IS_ERR(imx214->xclk)) {
		dev_err(dev, "could not get xclk\n");
		return PTR_ERR(imx214->xclk);
	}

	ret = clk_set_rate(imx214->xclk, IMX214_DEFAULT_CLK_FREQ);
	if (ret) {
		dev_err(dev, "could not set xclk frequency\n");
		return ret;
	}

	ret = imx214_get_regulators(dev, imx214);
	if (ret < 0) {
		dev_err(dev, "cannot get regulators\n");
		return ret;
	}

	imx214->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(imx214->enable_gpio)) {
		dev_err(dev, "cannot get enable gpio\n");
		return PTR_ERR(imx214->enable_gpio);
	}

	imx214->regmap = devm_regmap_init_i2c(client, &sensor_regmap_config);
	if (IS_ERR(imx214->regmap)) {
		dev_err(dev, "regmap init failed\n");
		return PTR_ERR(imx214->regmap);
	}

	v4l2_i2c_subdev_init(&imx214->sd, client, &imx214_subdev_ops);

	imx214->cur_mode = &imx214_modes[0];

	/*
	 * Enable power initially, to avoid warnings
	 * from clk_disable on power_off
	 */
	imx214_power_on(imx214->dev);

	ret = imx214_identify_module(imx214);
	if (ret) {
		dev_err(&client->dev, "failed to find sensor: %d\n", ret);
		return ret;
	}

	pm_runtime_set_active(imx214->dev);
	pm_runtime_enable(imx214->dev);
	pm_runtime_idle(imx214->dev);

	v4l2_ctrl_handler_init(&imx214->ctrls, 3);

	imx214->pixel_rate = v4l2_ctrl_new_std(&imx214->ctrls, NULL,
					       V4L2_CID_PIXEL_RATE, 0,
					       IMX214_DEFAULT_PIXEL_RATE, 1,
					       IMX214_DEFAULT_PIXEL_RATE);
	imx214->link_freq = v4l2_ctrl_new_int_menu(&imx214->ctrls, NULL,
						   V4L2_CID_LINK_FREQ,
						   ARRAY_SIZE(link_freq) - 1,
						   0, link_freq);
	if (imx214->link_freq)
		imx214->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	h_blank = to_pixels_per_line(imx214->cur_mode->hts) - imx214->cur_mode->width;
	imx214->hblank = v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops,
					V4L2_CID_HBLANK, h_blank, h_blank, 1,
					h_blank);
	if (imx214->hblank)
		imx214->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	imx214->vblank = v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops,
					V4L2_CID_VBLANK,
					imx214->cur_mode->vts_min - imx214->cur_mode->height,
					IMX214_VTS_MAX - imx214->cur_mode->height, 1,
					imx214->cur_mode->vts_def - imx214->cur_mode->height);

	v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops,
			  V4L2_CID_HFLIP, 0, 1, 1, 0);

	v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops,
			  V4L2_CID_VFLIP, 0, 1, 1, 0);

	v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops, V4L2_CID_ANALOGUE_GAIN,
			  IMX214_AGAIN_MIN, IMX214_AGAIN_MAX,
			  IMX214_AGAIN_STEP, IMX214_AGAIN_MIN);

	v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops, V4L2_CID_DIGITAL_GAIN,
			  IMX214_DGAIN_MIN, IMX214_DGAIN_MAX,
			  IMX214_DGAIN_STEP, IMX214_DGAIN_MIN);

	/*
	 * WARNING!
	 * Values obtained reverse engineering blobs and/or devices.
	 * Ranges and functionality might be wrong.
	 *
	 * Sony, please release some register set documentation for the
	 * device.
	 *
	 * Yours sincerely, Ricardo.
	 */
	imx214->exposure = v4l2_ctrl_new_std(&imx214->ctrls, &imx214_ctrl_ops,
					     V4L2_CID_EXPOSURE,
					     0, 3184, 1, 0x0c70);

	imx214->unit_size = v4l2_ctrl_new_std_compound(&imx214->ctrls,
				NULL,
				V4L2_CID_UNIT_CELL_SIZE,
				v4l2_ctrl_ptr_create((void *)&unit_size));
	ret = imx214->ctrls.error;
	if (ret) {
		dev_err(&client->dev, "%s control init failed (%d)\n",
			__func__, ret);
		goto free_ctrl;
	}

	imx214->sd.ctrl_handler = &imx214->ctrls;
	mutex_init(&imx214->mutex);
	imx214->ctrls.lock = &imx214->mutex;

	imx214->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	imx214->pad.flags = MEDIA_PAD_FL_SOURCE;
	imx214->sd.dev = &client->dev;
	imx214->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	// Init ExtCMD
	imx214_init_ext_controls(&imx214->ctrls);

	dev_dbg(&client->dev, "imx214->sd.name: %s, dev->of_node->name: %s\n",
		imx214->sd.name, dev->of_node->name);
	if (V4L2_SUBDEV_NAME_SIZE - strlen(imx214->sd.name) - 2
		< strlen(dev->of_node->name)) {
		dev_err(&client->dev,
			"the string length of (sd.name + of_node->name) is too long.\n");
		return -EINVAL;
	}
	strncat(imx214->sd.name, " ", 1);
	strncat(imx214->sd.name, dev->of_node->name,
		V4L2_SUBDEV_NAME_SIZE - strlen(imx214->sd.name) - 2);
	dev_dbg(&client->dev, "after: imx214->sd.name: %s\n", imx214->sd.name);


	ret = media_entity_pads_init(&imx214->sd.entity, 1, &imx214->pad);
	if (ret < 0) {
		dev_err(dev, "could not register media entity\n");
		goto free_ctrl;
	}

	imx214_entity_init_cfg(&imx214->sd, NULL);

	ret = v4l2_async_register_subdev_sensor(&imx214->sd);
	if (ret < 0) {
		dev_err(dev, "could not register v4l2 device\n");
		goto free_entity;
	}

    dev_info(dev, "--- %s -", __func__);

	return 0;

free_entity:
	media_entity_cleanup(&imx214->sd.entity);
free_ctrl:
	mutex_destroy(&imx214->mutex);
	v4l2_ctrl_handler_free(&imx214->ctrls);
	pm_runtime_disable(imx214->dev);

	return ret;
}

static int imx214_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx214 *imx214 = to_imx214(sd);

	v4l2_async_unregister_subdev(&imx214->sd);
	media_entity_cleanup(&imx214->sd.entity);
	v4l2_ctrl_handler_free(&imx214->ctrls);

	pm_runtime_disable(&client->dev);
	pm_runtime_set_suspended(&client->dev);

	mutex_destroy(&imx214->mutex);

	return 0;
}

static const struct of_device_id imx214_of_match[] = {
	{ .compatible = "sony,imx214" },
	{ }
};
MODULE_DEVICE_TABLE(of, imx214_of_match);

static const struct dev_pm_ops imx214_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(imx214_suspend, imx214_resume)
	SET_RUNTIME_PM_OPS(imx214_power_off, imx214_power_on, NULL)
};

static struct i2c_driver imx214_i2c_driver = {
	.driver = {
		.of_match_table = imx214_of_match,
		.pm = &imx214_pm_ops,
		.name  = "imx214",
	},
	.probe_new  = imx214_probe,
	.remove = imx214_remove,
};

module_i2c_driver(imx214_i2c_driver);

MODULE_DESCRIPTION("Sony IMX214 Camera driver");
MODULE_AUTHOR("Ricardo Ribalda <ribalda@kernel.org>");
MODULE_LICENSE("GPL v2");
