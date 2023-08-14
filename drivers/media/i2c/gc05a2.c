// SPDX-License-Identifier: GPL-2.0
/*
 * gc05a2.c - gc05a2 sensor driver
 *
 * Copyright 2023 Mediatek
 *
 * Zhi Mao <zhi.mao@mediatek.com>
 */

#include <asm/unaligned.h>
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

//=========================================
#define GC05A2_REG_VALUE_08BIT		1
#define GC05A2_REG_VALUE_16BIT		2
//#define GC05A2_REG_VALUE_24BIT		3

#define GC05A2_REG_CHIP_ID			0x03f0
#define GC05A2_CHIP_ID				0x05a2

#define GC05A2_REG_TEST_PATTERN_EN	0x008c
#define GC05A2_REG_TEST_PATTERN_IDX	0x008d
#define GC05A2_TEST_PATTERN_EN	    0x01

#define GC05A2_STRAEMING_REG		0x0100

#define GC05A2_SCLK					224000000LL

#define GC05A2_DEFAULT_CLK_FREQ		24000000
#define GC05A2_FPS					30
#define GC05A2_MBUS_CODE			MEDIA_BUS_FMT_SGRBG10_1X10

#define GC05A2_DATA_LANES			2

//for 1280*720@60fps
#define GC05A2_LINK_FREQ_224MHZ		224000000ULL
//for 2592*1944@30fps
#define GC05A2_LINK_FREQ_448MHZ		448000000ULL


#define GC05A2_RGB_DEPTH			10

//frame length
#define GC05A2_FL_REG				0x0340
#define GC05A2_VTS_30FPS			2032
#define GC05A2_VTS_30FPS_MIN		2032
#define GC05A2_VTS_60FPS			1032
#define GC05A2_VTS_60FPS_MIN		1032
#define GC05A2_VTS_MAX				0xffff

// line length
#define GC05A2_LL_REG				0x0342
#define GC05A2_HTS_30FPS			3664
#define GC05A2_HTS_60FPS			3616


#define GC05A2_EXP_REG				0x0202
#define GC05A2_EXP_MARGIN			16
#define GC05A2_EXP_MIN		        4
#define GC05A2_EXP_STEP		        1

#define GC05A2_FLIP_REG				0x0101
#define GC05A2_FLIP_H_MASK			0x1
#define GC05A2_FLIP_V_MASK			0x2

#define GC05A2_AGAIN_REG			0x0204
#define GC05A2_AGAIN_MIN			1024
#define GC05A2_AGAIN_MAX			1024*16
#define GC05A2_AGAIN_STEP			1

//=========================================


#define sizeof_u32(__struct_name__) (sizeof(__struct_name__) / sizeof(u32))
#define sizeof_u16(__struct_name__) (sizeof(__struct_name__) / sizeof(u16))


//============================================================
//============================================================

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

//============================================================
//============================================================
static const char *const gc05a2_test_pattern_menu[] = {
	"No Pattern",
	"Color Bar",
	"Fade_to_gray_Color Bar",
	"PN9",
	"Horizental_gradient",
	"Checkboard Pattern",
	"Slant",
	"Resolution",
	"Solid Black",
	"Solid White",
};

enum {
	GC05A2_LINK_FREQ_448MHZ_CFG,
	GC05A2_LINK_FREQ_224MHZ_CFG,
};

static const s64 link_freq_menu_items[] = {
    GC05A2_LINK_FREQ_448MHZ,
    GC05A2_LINK_FREQ_224MHZ,
};

static const char *const gc05a2_supply_name[] = {
	"avdd",
	"dvdd",
	"dovdd",
};

#define GC05A2_NUM_SUPPLIES ARRAY_SIZE(gc05a2_supply_name)

struct gc05a2 {
	struct device *dev;
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct v4l2_mbus_framefmt fmt;
	struct i2c_client *client;

	struct v4l2_rect crop;

	struct clk *xclk;
	struct regulator_bulk_data	supplies[GC05A2_NUM_SUPPLIES];
	struct gpio_desc *enable_gpio;

//	struct regmap *regmap;

	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *hblank;

	/*
	 * Serialize control access, get/set format, get selection
	 * and start streaming.
	 */
	struct mutex mutex;

	bool streaming;

	/* Current mode */
	const struct gc05a2_mode *cur_mode;
};


struct reg_8 {
	u16 address;
	u8 val;
};

struct gc05a2_reg_list {
	u32 num_of_regs;
	const struct reg_8 *regs;
};

struct gc05a2_link_freq_config {
	const struct gc05a2_reg_list reg_list;
};

enum {
	GC05A2_TABLE_WAIT_MS = 0,
	GC05A2_TABLE_END,
};

static const struct reg_8 mode_2592x1944[] = {
    /*system*/
    {0x0135, 0x01},

    /*pre_setting*/
    {0x0084, 0x21},
    {0x0d05, 0xcc},
    {0x0218, 0x00},
    {0x005e, 0x48},
    {0x0d06, 0x01},
    {0x0007, 0x16},
    {0x0101, 0x00},

    /*analog*/
    {0x0342, 0x07},
    {0x0343, 0x28},
    {0x0220, 0x07},
    {0x0221, 0xd0},
    {0x0202, 0x07},
    {0x0203, 0x32},
    {0x0340, 0x07},
    {0x0341, 0xf0},
    {0x0219, 0x00},
    {0x0346, 0x00},
    {0x0347, 0x04},
    {0x0d14, 0x00},
    {0x0d13, 0x05},
    {0x0d16, 0x05},
    {0x0d15, 0x1d},
    {0x00c0, 0x0a},
    {0x00c1, 0x30},
    {0x034a, 0x07},
    {0x034b, 0xa8},
    {0x0e0a, 0x00},
    {0x0e0b, 0x00},
    {0x0e0e, 0x03},
    {0x0e0f, 0x00},
    {0x0e06, 0x0a},
    {0x0e23, 0x15},
    {0x0e24, 0x15},
    {0x0e2a, 0x10},
    {0x0e2b, 0x10},
    {0x0e17, 0x49},
    {0x0e1b, 0x1c},
    {0x0e3a, 0x36},
    {0x0d11, 0x84},
    {0x0e52, 0x14},
    {0x000b, 0x10},
    {0x0008, 0x08},
    {0x0223, 0x17},
    {0x0d27, 0x39},
    {0x0d22, 0x00},
    {0x03f6, 0x0d},
    {0x0d04, 0x07},
    {0x03f3, 0x72},
    {0x03f4, 0xb8},
    {0x03f5, 0xbc},
    {0x0d02, 0x73},

    /*auto load  start*/
    {0x00cb, 0x00},

    /*OUT 2592*1944*/
    {0x0350, 0x01},
    {0x0353, 0x00},
    {0x0354, 0x08},
    {0x034c, 0x0a},
    {0x034d, 0x20},
    {0x021f, 0x14},

    /*MIPI*/
    {0x0107, 0x05},
    {0x0117, 0x01},
    {0x0d81, 0x00},
    {0x0d84, 0x0c},
    {0x0d85, 0xa8},
    {0x0d86, 0x06},
    {0x0d87, 0x55},
    {0x0db3, 0x06},
    {0x0db4, 0x08},
    {0x0db5, 0x1e},
    {0x0db6, 0x02},
    {0x0db8, 0x12},
    {0x0db9, 0x0a},
    {0x0d93, 0x06},
    {0x0d94, 0x09},
    {0x0d95, 0x0d},
    {0x0d99, 0x0b},
    {0x0084, 0x01},

    /*OUT*/
    {0x0110, 0x01},

	{GC05A2_TABLE_END, 0x00}
};

static const struct reg_8 mode_1280x720[] = {
    /*system*/
    {0x0135, 0x05},

    /*pre_setting*/
    {0x0084, 0x21},
    {0x0d05, 0xcc},
    {0x0218, 0x80},
    {0x005e, 0x49},
    {0x0d06, 0x81},
    {0x0007, 0x16},
    {0x0101, 0x00},

    /*analog*/
    {0x0342, 0x07},
    {0x0343, 0x10},
    {0x0220, 0x07},
    {0x0221, 0xd0},
    {0x0202, 0x03},
    {0x0203, 0x32},
    {0x0340, 0x04},
    {0x0341, 0x08},
    {0x0219, 0x00},
    {0x0346, 0x01},
    {0x0347, 0x00},
    {0x0d14, 0x00},
    {0x0d13, 0x05},
    {0x0d16, 0x05},
    {0x0d15, 0x1d},
    {0x00c0, 0x0a},
    {0x00c1, 0x30},
    {0x034a, 0x05},
    {0x034b, 0xb0},
    {0x0e0a, 0x00},
    {0x0e0b, 0x00},
    {0x0e0e, 0x03},
    {0x0e0f, 0x00},
    {0x0e06, 0x0a},
    {0x0e23, 0x15},
    {0x0e24, 0x15},
    {0x0e2a, 0x10},
    {0x0e2b, 0x10},
    {0x0e17, 0x49},
    {0x0e1b, 0x1c},
    {0x0e3a, 0x36},
    {0x0d11, 0x84},
    {0x0e52, 0x14},
    {0x000b, 0x0e},
    {0x0008, 0x03},
    {0x0223, 0x16},
    {0x0d27, 0x39},
    {0x0d22, 0x00},
    {0x03f6, 0x0d},
    {0x0d04, 0x07},
    {0x03f3, 0x72},
    {0x03f4, 0xb8},
    {0x03f5, 0xbc},
    {0x0d02, 0x73},

    /*auto load start*/
    {0x00cb, 0xfc},

    /*OUT 1280x720*/
    {0x0350, 0x01},
    {0x0353, 0x00},
    {0x0354, 0x0c},
    {0x034c, 0x05},
    {0x034d, 0x00},
    {0x021f, 0x14},

    /*MIPI*/
    {0x0107, 0x05},
    {0x0117, 0x01},
    {0x0d81, 0x00},
    {0x0d84, 0x06},
    {0x0d85, 0x40},
    {0x0d86, 0x03},
    {0x0d87, 0x21},
    {0x0db3, 0x03},
    {0x0db4, 0x04},
    {0x0db5, 0x0d},
    {0x0db6, 0x01},
    {0x0db8, 0x04},
    {0x0db9, 0x06},
    {0x0d93, 0x03},
    {0x0d94, 0x04},
    {0x0d95, 0x05},
    {0x0d99, 0x06},
    {0x0084, 0x01},

    /*OUT*/
    {0x0110, 0x01},

	{GC05A2_TABLE_END, 0x00}
};


static const struct reg_8 mode_table_common[] = {

	{GC05A2_STRAEMING_REG, 0x00},
    /*system*/
    {0x0315, 0xd4},
    {0x0d06, 0x01},
    {0x0a70, 0x80},
    {0x031a, 0x00},
    {0x0314, 0x00},
    {0x0130, 0x08},
    {0x0132, 0x01},

    {0x0136, 0x38},
    {0x0137, 0x03},
    {0x0134, 0x5b},
    {0x031c, 0xe0},
    {0x0d82, 0x14},
    {0x0dd1, 0x56},

    /*gate_mode*/
    {0x0af4, 0x01},
    {0x0002, 0x10},
    {0x00c3, 0x34},

    /*auto load start*/
    {0x00c4, 0x00},
    {0x00c5, 0x01},
    {0x0af6, 0x00},
    {0x0ba0, 0x17},
    {0x0ba1, 0x00},
    {0x0ba2, 0x00},
    {0x0ba3, 0x00},
    {0x0ba4, 0x03},
    {0x0ba5, 0x00},
    {0x0ba6, 0x00},
    {0x0ba7, 0x00},
    {0x0ba8, 0x40},
    {0x0ba9, 0x00},
    {0x0baa, 0x00},
    {0x0bab, 0x00},
    {0x0bac, 0x40},
    {0x0bad, 0x00},
    {0x0bae, 0x00},
    {0x0baf, 0x00},
    {0x0bb0, 0x02},
    {0x0bb1, 0x00},
    {0x0bb2, 0x00},
    {0x0bb3, 0x00},
    {0x0bb8, 0x02},
    {0x0bb9, 0x00},
    {0x0bba, 0x00},
    {0x0bbb, 0x00},
    {0x0a70, 0x80},
    {0x0a71, 0x00},
    {0x0a72, 0x00},
    {0x0a66, 0x00},
    {0x0a67, 0x80},
    {0x0a4d, 0x4e},
    {0x0a50, 0x00},
    {0x0a4f, 0x0c},
    {0x0a66, 0x00},
    {0x00ca, 0x00},

    {0x00cc, 0x00},
    {0x00cd, 0x00},
    {0x0aa1, 0x00},
    {0x0aa2, 0xe0},
    {0x0aa3, 0x00},
    {0x0aa4, 0x40},
    {0x0a90, 0x03},
    {0x0a91, 0x0e},
    {0x0a94, 0x80},

    /*standby*/
    {0x0af6, 0x20},
    {0x0b00, 0x91},
    {0x0b01, 0x17},
    {0x0b02, 0x01},
    {0x0b03, 0x00},
    {0x0b04, 0x01},
    {0x0b05, 0x17},
    {0x0b06, 0x01},
    {0x0b07, 0x00},
    {0x0ae9, 0x01},
    {0x0aea, 0x02},
    {0x0ae8, 0x53},
    {0x0ae8, 0x43},

    /*gain_partition*/
    {0x0af6, 0x30},
    {0x0b00, 0x08},
    {0x0b01, 0x0f},
    {0x0b02, 0x00},
    {0x0b04, 0x1c},
    {0x0b05, 0x24},
    {0x0b06, 0x00},
    {0x0b08, 0x30},
    {0x0b09, 0x40},
    {0x0b0a, 0x00},
    {0x0b0c, 0x0e},
    {0x0b0d, 0x2a},
    {0x0b0e, 0x00},
    {0x0b10, 0x0e},
    {0x0b11, 0x2b},
    {0x0b12, 0x00},
    {0x0b14, 0x0e},
    {0x0b15, 0x23},
    {0x0b16, 0x00},
    {0x0b18, 0x0e},
    {0x0b19, 0x24},
    {0x0b1a, 0x00},
    {0x0b1c, 0x0c},
    {0x0b1d, 0x0c},
    {0x0b1e, 0x00},
    {0x0b20, 0x03},
    {0x0b21, 0x03},
    {0x0b22, 0x00},
    {0x0b24, 0x0e},
    {0x0b25, 0x0e},
    {0x0b26, 0x00},
    {0x0b28, 0x03},
    {0x0b29, 0x03},
    {0x0b2a, 0x00},
    {0x0b2c, 0x12},
    {0x0b2d, 0x12},
    {0x0b2e, 0x00},
    {0x0b30, 0x08},
    {0x0b31, 0x08},
    {0x0b32, 0x00},
    {0x0b34, 0x14},
    {0x0b35, 0x14},
    {0x0b36, 0x00},
    {0x0b38, 0x10},
    {0x0b39, 0x10},
    {0x0b3a, 0x00},
    {0x0b3c, 0x16},
    {0x0b3d, 0x16},
    {0x0b3e, 0x00},
    {0x0b40, 0x10},
    {0x0b41, 0x10},
    {0x0b42, 0x00},
    {0x0b44, 0x19},
    {0x0b45, 0x19},
    {0x0b46, 0x00},
    {0x0b48, 0x16},
    {0x0b49, 0x16},
    {0x0b4a, 0x00},
    {0x0b4c, 0x19},
    {0x0b4d, 0x19},
    {0x0b4e, 0x00},
    {0x0b50, 0x16},
    {0x0b51, 0x16},
    {0x0b52, 0x00},
    {0x0b80, 0x01},
    {0x0b81, 0x00},
    {0x0b82, 0x00},
    {0x0b84, 0x00},
    {0x0b85, 0x00},
    {0x0b86, 0x00},
    {0x0b88, 0x01},
    {0x0b89, 0x6a},
    {0x0b8a, 0x00},
    {0x0b8c, 0x00},
    {0x0b8d, 0x01},
    {0x0b8e, 0x00},
    {0x0b90, 0x01},
    {0x0b91, 0xf6},
    {0x0b92, 0x00},
    {0x0b94, 0x00},
    {0x0b95, 0x02},
    {0x0b96, 0x00},
    {0x0b98, 0x02},
    {0x0b99, 0xc4},
    {0x0b9a, 0x00},
    {0x0b9c, 0x00},
    {0x0b9d, 0x03},
    {0x0b9e, 0x00},
    {0x0ba0, 0x03},
    {0x0ba1, 0xd8},
    {0x0ba2, 0x00},
    {0x0ba4, 0x00},
    {0x0ba5, 0x04},
    {0x0ba6, 0x00},
    {0x0ba8, 0x05},
    {0x0ba9, 0x4d},
    {0x0baa, 0x00},
    {0x0bac, 0x00},
    {0x0bad, 0x05},
    {0x0bae, 0x00},
    {0x0bb0, 0x07},
    {0x0bb1, 0x3e},
    {0x0bb2, 0x00},
    {0x0bb4, 0x00},
    {0x0bb5, 0x06},
    {0x0bb6, 0x00},
    {0x0bb8, 0x0a},
    {0x0bb9, 0x1a},
    {0x0bba, 0x00},
    {0x0bbc, 0x09},
    {0x0bbd, 0x36},
    {0x0bbe, 0x00},
    {0x0bc0, 0x0e},
    {0x0bc1, 0x66},
    {0x0bc2, 0x00},
    {0x0bc4, 0x10},
    {0x0bc5, 0x06},
    {0x0bc6, 0x00},
    {0x02c1, 0xe0},
    {0x0207, 0x04},
    {0x02c2, 0x10},
    {0x02c3, 0x74},
    {0x02c5, 0x09},
    {0x02c1, 0xe0},
    {0x0207, 0x04},
    {0x02c2, 0x10},
    {0x02c5, 0x09},
    {0x02c1, 0xe0},
    {0x0207, 0x04},
    {0x02c2, 0x10},
    {0x02c5, 0x09},

    /*auto load CH_GAIN*/
    {0x0aa1, 0x15},
    {0x0aa2, 0x50},
    {0x0aa3, 0x00},
    {0x0aa4, 0x09},
    {0x0a90, 0x25},
    {0x0a91, 0x0e},
    {0x0a94, 0x80},

    /*ISP*/
    {0x0050, 0x00},
    {0x0089, 0x83},
    {0x005a, 0x40},
    {0x00c3, 0x35},
    {0x00c4, 0x80},
    {0x0080, 0x10},
    {0x0040, 0x12},
    {0x0053, 0x0a},
    {0x0054, 0x44},
    {0x0055, 0x32},
    {0x0058, 0x89},
    {0x004a, 0x03},
    {0x0048, 0xf0},
    {0x0049, 0x0f},
    {0x0041, 0x20},
    {0x0043, 0x0a},
    {0x009d, 0x08},
    {0x0236, 0x40},

    /*gain*/
    {0x0204, 0x04},
    {0x0205, 0x00},
    {0x02b3, 0x00},
    {0x02b4, 0x00},
    {0x009e, 0x01},
    {0x009f, 0x94},

    /*auto load REG*/
    {0x0aa1, 0x10},
    {0x0aa2, 0xf8},
    {0x0aa3, 0x00},
    {0x0aa4, 0x1f},
    {0x0a90, 0x11},
    {0x0a91, 0x0e},
    {0x0a94, 0x80},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x0a90, 0x00},
    {0x0a70, 0x00},
    {0x0a67, 0x00},
    {0x0af4, 0x29},

    /*DPHY*/
    {0x0d80, 0x07},
    {0x0dd3, 0x18},

    /*CISCTL_Reset*/
    {0x031c, 0x80},
    {0x03fe, 0x30},
    {0x0d17, 0x06},
    {0x03fe, 0x00},
    {0x0d17, 0x00},
    {0x031c, 0x93},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x03fe, 0x00},
    {0x031c, 0x80},
    {0x03fe, 0x30},
    {0x0d17, 0x06},
    {0x03fe, 0x00},
    {0x0d17, 0x00},
    {0x031c, 0x93},

	{GC05A2_TABLE_END, 0x00}
};

static const struct gc05a2_link_freq_config link_freq_configs[] = {
	[GC05A2_LINK_FREQ_448MHZ_CFG] = {
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_table_common),
			.regs = mode_table_common,
		}
	},
	[GC05A2_LINK_FREQ_224MHZ_CFG] = {
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_table_common),
			.regs = mode_table_common,
		}
	},

	// TODO:
};

enum {
	GC05A2_PREV,
	GC05A2_HS,
};

/*
 * Declare modes in order, from biggest
 * to smallest height.
 */
static const struct gc05a2_mode {
	u8  mode_id;
	u32 width;
	u32 height;
	const struct gc05a2_reg_list reg_list;

	u32 hts; /* Horizontal timining size */
	u32 vts_def; /* Default vertical timining size */
	u32 vts_min; /* Min vertical timining size */
	u32 link_freq_index; /* Link frequency needed for this resolution */
	u32 max_framerate;

} gc05a2_modes[] = {
	{
		.mode_id = GC05A2_PREV,
		.width = 2592,
		.height = 1944,
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_2592x1944),
			.regs = mode_2592x1944,
		},
		.link_freq_index = GC05A2_LINK_FREQ_448MHZ_CFG,

		.hts = GC05A2_HTS_30FPS,
		.vts_def = GC05A2_VTS_30FPS,
		.vts_min = GC05A2_VTS_30FPS_MIN,
		.max_framerate = 300,
	},
	{
		.mode_id = GC05A2_HS,
		.width = 1280,
		.height = 720,
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_1280x720),
			.regs = mode_1280x720,
		},
		.link_freq_index = GC05A2_LINK_FREQ_224MHZ_CFG,

		.hts = GC05A2_HTS_60FPS,
		.vts_def = GC05A2_VTS_60FPS,
		.vts_min = GC05A2_VTS_60FPS_MIN,
		.max_framerate = 600,
	},
};

static struct mtk_mbus_frame_desc_entry frame_desc_prev[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 2592,
			.vsize = 1944,
		},
	},
};

static struct mtk_mbus_frame_desc_entry frame_desc_hs_vid[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 1280,
			.vsize = 720,
		},
	},
};

static u64 to_pixel_rate(u32 f_index)
{
	u64 pixel_rate = link_freq_menu_items[f_index] * 2 * GC05A2_DATA_LANES;

	do_div(pixel_rate, GC05A2_RGB_DEPTH);

	return pixel_rate;
}

static u64 __maybe_unused to_pixels_per_line(u32 hts, u32 f_index)
{
	u64 ppl = hts * to_pixel_rate(f_index);

	do_div(ppl, GC05A2_SCLK);

	return ppl;
}

static int get_frame_desc(int scenario_id, struct mtk_mbus_frame_desc *fd)
{
	switch (scenario_id) {
	case GC05A2_PREV:
		fd->type = MTK_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_prev);
		memcpy(fd->entry, frame_desc_prev, sizeof(frame_desc_prev));
		break;

	case GC05A2_HS:
		fd->type = MTK_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_hs_vid);
		memcpy(fd->entry, frame_desc_hs_vid, sizeof(frame_desc_hs_vid));
		break;

	default:
		fd->type = MTK_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_prev);
		memcpy(fd->entry, frame_desc_prev, sizeof(frame_desc_prev));
		break;
	};

	return 0;
}

static int gc05a2_read_reg(struct gc05a2 *gc05a2, u16 reg, u16 len, u32 *val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);
	struct i2c_msg msgs[2];
	u8 addr_buf[2];
	u8 data_buf[4] = {0};
	int ret;

	if (len > 4)
		return -EINVAL;

	put_unaligned_be16(reg, addr_buf);
	msgs[0].addr = client->addr;
	msgs[0].flags = 0;
	msgs[0].len = sizeof(addr_buf);
	msgs[0].buf = addr_buf;
	msgs[1].addr = client->addr;
	msgs[1].flags = I2C_M_RD;
	msgs[1].len = len;
	msgs[1].buf = &data_buf[4 - len];

	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret != ARRAY_SIZE(msgs))
		return -EIO;

	*val = get_unaligned_be32(data_buf);

	return 0;
}

static int gc05a2_write_reg(struct gc05a2 *gc05a2, u16 reg, u16 len, u32 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);
	u8 buf[6];

	if (len > 4)
		return -EINVAL;

	put_unaligned_be16(reg, buf);
	put_unaligned_be32(val << 8 * (4 - len), buf + 2);
	if (i2c_master_send(client, buf, len + 2) != len + 2)
		return -EIO;

	return 0;
}

static int gc05a2_write_reg_list(struct gc05a2 *gc05a2,
                                 const struct gc05a2_reg_list *r_list)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);
	unsigned int i;
	int ret;

	for (i = 0; i < r_list->num_of_regs; i++) {

		if (r_list->regs[i].address == GC05A2_TABLE_WAIT_MS) {
			usleep_range(r_list->regs[i].val * 1000,
			             r_list->regs[i].val * 1000 + 500);
			continue;
		}

		if (r_list->regs[i].address == GC05A2_TABLE_END) {
			break;
		}

		ret = gc05a2_write_reg(gc05a2, r_list->regs[i].address,
		                       GC05A2_REG_VALUE_08BIT,
		                       r_list->regs[i].val);
		if (ret) {
			dev_err_ratelimited(&client->dev,
			                    "failed to write reg 0x%4.4x. error = %d",
			                    r_list->regs[i].address, ret);
			return ret;
		}
	}

	return 0;
}

static int gc05a2_identify_module(struct gc05a2 *gc05a2)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);
	int ret;
	u32 val;
	uint retry = 2;

	do {
		ret = gc05a2_read_reg(gc05a2, GC05A2_REG_CHIP_ID,
							  GC05A2_REG_VALUE_16BIT, &val);

		if (val == GC05A2_CHIP_ID) {
			dev_info(&client->dev, "sensor_id: 0x%04x\n", val);
			return 0;
		}

		dev_err(&client->dev, "chip id mismatch: 0x%x!=0x%x",
				GC05A2_CHIP_ID, val);

		msleep(10);
		retry --;
	} while (retry > 0);

	return -ENXIO;
}

static inline struct gc05a2 *to_gc05a2(struct v4l2_subdev *sd)
{
	return container_of(sd, struct gc05a2, sd);
}

static int __maybe_unused gc05a2_power_on(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a2 *gc05a2 = to_gc05a2(sd);
	int ret;

	dev_info(dev, "--- %s +", __func__);

	gpiod_set_value_cansleep(gc05a2->enable_gpio, 0);
	usleep_range(2000, 3000);

	ret = regulator_bulk_enable(GC05A2_NUM_SUPPLIES, gc05a2->supplies);
	if (ret < 0) {
		dev_err(gc05a2->dev, "failed to enable regulators: %d\n", ret);
		return ret;
	}

	//usleep_range(2000, 3000);

	ret = clk_prepare_enable(gc05a2->xclk);
	if (ret < 0) {
		regulator_bulk_disable(GC05A2_NUM_SUPPLIES, gc05a2->supplies);
		dev_err(gc05a2->dev, "clk prepare enable failed\n");
		return ret;
	}

	usleep_range(2000, 3000);

	gpiod_set_value_cansleep(gc05a2->enable_gpio, 1);
	usleep_range(12000, 15000);

	dev_info(dev, "--- %s -", __func__);

	return 0;
}

static int __maybe_unused gc05a2_power_off(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a2 *gc05a2 = to_gc05a2(sd);

	dev_info(dev, "--- %s +", __func__);

	gpiod_set_value_cansleep(gc05a2->enable_gpio, 0);

	clk_disable_unprepare(gc05a2->xclk);

	regulator_bulk_disable(GC05A2_NUM_SUPPLIES, gc05a2->supplies);
	usleep_range(10, 20);

	dev_info(dev, "--- %s -", __func__);

	return 0;
}

static int gc05a2_enum_mbus_code(struct v4l2_subdev *sd,
                                 struct v4l2_subdev_state *sd_state,
                                 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index > 0)
		return -EINVAL;

	code->code = GC05A2_MBUS_CODE;

	return 0;
}

static int gc05a2_enum_frame_size(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_state *sd_state,
                                  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->code != GC05A2_MBUS_CODE)
		return -EINVAL;

	if (fse->index >= ARRAY_SIZE(gc05a2_modes))
		return -EINVAL;

	fse->min_width = fse->max_width = gc05a2_modes[fse->index].width;
	fse->min_height = fse->max_height = gc05a2_modes[fse->index].height;

	return 0;
}

#ifdef CONFIG_VIDEO_ADV_DEBUG
static int gc05a2_g_register(struct v4l2_subdev *subdev,
                             struct v4l2_dbg_register *reg)
{
	int ret;
	u32 val;
	struct gc05a2 *gc05a2 = container_of(subdev, struct gc05a2, sd);

	ret = gc05a2_read_reg(gc05a2, reg->reg,
	                      GC05A2_REG_VALUE_08BIT, &val);
	if (ret < 0)
		return ret;

	reg->val = val;
	reg->size = 1;

	return 0;
}

static int gc05a2_s_register(struct v4l2_subdev *subdev,
                             const struct v4l2_dbg_register *reg)
{
	struct gc05a2 *gc05a2 = container_of(subdev, struct gc05a2, sd);

	return gc05a2_write_reg(gc05a2, reg->reg,
	                        GC05A2_REG_VALUE_08BIT, reg->val & 0xff);
}

#endif

static const struct v4l2_subdev_core_ops gc05a2_core_ops = {
#ifdef CONFIG_VIDEO_ADV_DEBUG
	.g_register = gc05a2_g_register,
	.s_register = gc05a2_s_register,
#endif
};

static struct v4l2_mbus_framefmt *
__gc05a2_get_pad_format(struct gc05a2 *gc05a2,
                        struct v4l2_subdev_state *sd_state,
                        unsigned int pad,
                        enum v4l2_subdev_format_whence which)
{
	switch (which) {
	case V4L2_SUBDEV_FORMAT_TRY:
		return v4l2_subdev_get_try_format(&gc05a2->sd, sd_state, pad);
	case V4L2_SUBDEV_FORMAT_ACTIVE:
		return &gc05a2->fmt;
	default:
		return NULL;
	}
}

static int gc05a2_get_format(struct v4l2_subdev *sd,
                             struct v4l2_subdev_state *sd_state,
                             struct v4l2_subdev_format *format)
{
	struct gc05a2 *gc05a2 = to_gc05a2(sd);

	mutex_lock(&gc05a2->mutex);
	format->format = *__gc05a2_get_pad_format(gc05a2, sd_state,
	                 format->pad,
	                 format->which);
	mutex_unlock(&gc05a2->mutex);

	return 0;
}

static struct v4l2_rect *
__gc05a2_get_pad_crop(struct gc05a2 *gc05a2,
                      struct v4l2_subdev_state *sd_state,
                      unsigned int pad, enum v4l2_subdev_format_whence which)
{
	switch (which) {
	case V4L2_SUBDEV_FORMAT_TRY:
		return v4l2_subdev_get_try_crop(&gc05a2->sd, sd_state, pad);
	case V4L2_SUBDEV_FORMAT_ACTIVE:
		return &gc05a2->crop;
	default:
		return NULL;
	}
}

static int gc05a2_update_cur_mode_controls(struct gc05a2 *gc05a2)
{
	s64 exposure_max, h_blank;
	int ret = 0;

	ret = __v4l2_ctrl_modify_range(gc05a2->vblank,
						   gc05a2->cur_mode->vts_min - gc05a2->cur_mode->height,
						   GC05A2_VTS_MAX - gc05a2->cur_mode->height,
						   1,
						   gc05a2->cur_mode->vts_def - gc05a2->cur_mode->height);
	if (ret) {
		dev_err(gc05a2->dev, "VB ctrl range update failed\n");
	}

	h_blank = gc05a2->cur_mode->hts - gc05a2->cur_mode->width;
	ret = __v4l2_ctrl_modify_range(gc05a2->hblank,
						   h_blank, h_blank, 1, h_blank);
	if (ret) {
		dev_err(gc05a2->dev, "HB ctrl range update failed\n");
	}

	exposure_max = gc05a2->cur_mode->vts_def - GC05A2_EXP_MARGIN;
	ret = __v4l2_ctrl_modify_range(gc05a2->exposure,
						 GC05A2_EXP_MIN,
						 exposure_max,
						 GC05A2_EXP_STEP,
						 exposure_max);
	if (ret) {
		dev_err(gc05a2->dev, "exposure ctrl range update failed\n");
	}
	return ret;
}


static int gc05a2_set_format(struct v4l2_subdev *sd,
                             struct v4l2_subdev_state *sd_state,
                             struct v4l2_subdev_format *format)
{
	struct gc05a2 *gc05a2 = to_gc05a2(sd);
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);
	struct device *dev = &client->dev;
	struct v4l2_mbus_framefmt *__format;
	struct v4l2_rect *__crop;
	const struct gc05a2_mode *mode;

	mutex_lock(&gc05a2->mutex);

	dev_dbg(dev, "---- %s, format(W x H:%d x %d)  +",
	         __func__, format->format.width, format->format.height);

	__crop = __gc05a2_get_pad_crop(gc05a2, sd_state, format->pad,
	                               format->which);

	mode = v4l2_find_nearest_size(gc05a2_modes,
	                              ARRAY_SIZE(gc05a2_modes), width, height,
	                              format->format.width,
	                              format->format.height);

	dev_dbg(dev, "----nearest mode(W x H:%d x %d)",
	         mode->width, mode->height);

	__crop->width = mode->width;
	__crop->height = mode->height;

	__format = __gc05a2_get_pad_format(gc05a2, sd_state, format->pad,
	                                   format->which);
	__format->width = __crop->width;
	__format->height = __crop->height;
	__format->code = GC05A2_MBUS_CODE;
	__format->field = V4L2_FIELD_NONE;
	__format->colorspace = V4L2_COLORSPACE_SRGB;
	__format->ycbcr_enc = V4L2_MAP_YCBCR_ENC_DEFAULT(__format->colorspace);
	__format->quantization = V4L2_MAP_QUANTIZATION_DEFAULT(true,
	                         __format->colorspace, __format->ycbcr_enc);
	__format->xfer_func = V4L2_MAP_XFER_FUNC_DEFAULT(__format->colorspace);

	format->format = *__format;

	gc05a2->cur_mode = mode;
    gc05a2_update_cur_mode_controls(gc05a2);

	mutex_unlock(&gc05a2->mutex);

	return 0;
}

static int gc05a2_get_selection(struct v4l2_subdev *sd,
                                struct v4l2_subdev_state *sd_state,
                                struct v4l2_subdev_selection *sel)
{
	struct gc05a2 *gc05a2 = to_gc05a2(sd);

	if (sel->target != V4L2_SEL_TGT_CROP)
		return -EINVAL;

	mutex_lock(&gc05a2->mutex);
	sel->r = *__gc05a2_get_pad_crop(gc05a2, sd_state, sel->pad,
	                                sel->which);
	mutex_unlock(&gc05a2->mutex);
	return 0;
}

static int gc05a2_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_state *sd_state)
{
	struct v4l2_subdev_format fmt = { };

	fmt.which = sd_state ? V4L2_SUBDEV_FORMAT_TRY : V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.format.width = gc05a2_modes[0].width;
	fmt.format.height = gc05a2_modes[0].height;

	gc05a2_set_format(subdev, sd_state, &fmt);

	return 0;
}

static int gc05a2_set_ctrl_hflip(struct gc05a2 *gc05a2, u32 ctrl_val)
{
	int ret;
	u32 val;

	ret = gc05a2_read_reg(gc05a2, GC05A2_FLIP_REG,
	                      GC05A2_REG_VALUE_08BIT, &val);
	if (ret) {
		dev_err(gc05a2->dev, "read hflip register failed: %d\n", ret);
		return ret;
	}

	val = (ctrl_val) ? (val | GC05A2_FLIP_H_MASK)
	      : (val & ~GC05A2_FLIP_H_MASK);
	ret = gc05a2_write_reg(gc05a2, GC05A2_FLIP_REG,
	                       GC05A2_REG_VALUE_08BIT, val);
	if (ret < 0)
		dev_err(gc05a2->dev, "Error %d\n", ret);

	return ret;

}

static int gc05a2_set_ctrl_vflip(struct gc05a2 *gc05a2, u32 ctrl_val)
{
	int ret;
	u32 val;

	ret = gc05a2_read_reg(gc05a2, GC05A2_FLIP_REG,
	                      GC05A2_REG_VALUE_08BIT, &val);
	if (ret) {
		dev_err(gc05a2->dev, "read vflip register failed: %d\n", ret);
		return ret;
	}

	val = (ctrl_val) ? (val | GC05A2_FLIP_V_MASK)
	      : (val & ~GC05A2_FLIP_V_MASK);
	ret = gc05a2_write_reg(gc05a2, GC05A2_FLIP_REG,
	                       GC05A2_REG_VALUE_08BIT, val);
	if (ret < 0)
		dev_err(gc05a2->dev, "Error %d\n", ret);

	return ret;
}

static int gc05a2_test_pattern(struct gc05a2 *gc05a2, u32 pattern_menu)
{
	int ret = 0;
	u32 pattern = 0;
	if (pattern_menu) {
		// write bit16:0x0110 -> color bar
		switch (pattern_menu) {
		case 1:
		case 2:
		case 3:
		case 4:
		case 5:
		case 6:
		case 7:
			pattern = pattern_menu << 4;
			break;

		case 8:
			pattern = 0;
			break;

		case 9:
			pattern = 4;
			break;

		default:
			dev_dbg(gc05a2->dev, "invalid pattern menu!\n");
			break;
		}

		ret = gc05a2_write_reg(gc05a2, GC05A2_REG_TEST_PATTERN_EN,
							GC05A2_REG_VALUE_08BIT, GC05A2_TEST_PATTERN_EN);
		ret = gc05a2_write_reg(gc05a2, GC05A2_REG_TEST_PATTERN_IDX,
							GC05A2_REG_VALUE_08BIT, pattern);

	} else {
		ret = gc05a2_write_reg(gc05a2, GC05A2_REG_TEST_PATTERN_EN,
							GC05A2_REG_VALUE_08BIT, 0x00);
	}

	return ret;
}

static int set_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
//	struct gc05a2 *gc05a2 = container_of(ctrl->handler, struct gc05a2, ctrls);
//	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);

	switch (ctrl->id) {
    // TODO: add extension CMD

	}

	return ret;
}

static int gc05a2_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc05a2 *gc05a2 = container_of(ctrl->handler,
	                                     struct gc05a2, ctrls);
	int ret = 0;
	s64 exposure_max;

	if (ctrl->id == V4L2_CID_VBLANK) {
		/* Update max exposure while meeting expected vblanking */
		exposure_max = gc05a2->cur_mode->height + ctrl->val - GC05A2_EXP_MARGIN;
		__v4l2_ctrl_modify_range(gc05a2->exposure,
		                         gc05a2->exposure->minimum,
		                         exposure_max, gc05a2->exposure->step,
		                         exposure_max);
	}

	/*
	 * Applying V4L2 control value only happens
	 * when power is up for streaming
	 */
	if (!pm_runtime_get_if_in_use(gc05a2->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		//dev_info(gc05a2->dev, "V4L2_CID_EXPOSURE:0x%x\n", ctrl->val);
		ret = gc05a2_write_reg(gc05a2, GC05A2_EXP_REG,
		                       GC05A2_REG_VALUE_16BIT, ctrl->val);
		break;

	case V4L2_CID_ANALOGUE_GAIN:
		//dev_info(gc05a2->dev, "V4L2_CID_ANALOGUE_GAIN:0x%x\n", ctrl->val);
		ret = gc05a2_write_reg(gc05a2, GC05A2_AGAIN_REG,
		                       GC05A2_REG_VALUE_16BIT, ctrl->val);
		break;

	case V4L2_CID_VBLANK:
		dev_info(gc05a2->dev, "V4L2_CID_VBLANK:height:%d, V_BLNK:%d\n",
        		 gc05a2->cur_mode->height, ctrl->val);
		ret = gc05a2_write_reg(gc05a2, GC05A2_FL_REG,
		                       GC05A2_REG_VALUE_16BIT,
		                       gc05a2->cur_mode->height + ctrl->val);
		break;

	case V4L2_CID_HFLIP:
		gc05a2_set_ctrl_hflip(gc05a2, ctrl->val);
		break;

	case V4L2_CID_VFLIP:
		gc05a2_set_ctrl_vflip(gc05a2, ctrl->val);
		break;

	case V4L2_CID_TEST_PATTERN:
		ret = gc05a2_test_pattern(gc05a2, ctrl->val);
		break;

	default:
		ret = set_ext_ctrl(ctrl);
		break;
	}

	pm_runtime_put(gc05a2->dev);

	return ret;
}

static int get_volatile_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct gc05a2 *gc05a2 = container_of(ctrl->handler, struct gc05a2, ctrls);
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);

	dev_dbg(&client->dev, "---- %s, CMD:0x%x\n", __func__, ctrl->id);
	switch (ctrl->id) {
	case V4L2_CID_MTK_FRAME_DESC: {
		struct mtk_mbus_frame_desc *fd = ctrl->p_new.p;
		u32 scenario_id = 0;
		scenario_id = gc05a2->cur_mode->mode_id;

		dev_dbg(&client->dev, "---- V4L2_CID_MTK_FRAME_DESC:0x%x, scenario_id:%d\n",
		         V4L2_CID_MTK_FRAME_DESC, scenario_id);
		get_frame_desc(scenario_id, fd);
	}
	break;

	default:
		dev_info(&client->dev, "[gc05a2] %s, un-support CMD: 0x%x\n", __func__, ctrl->id);
		break;
	}

	return ret;
}

static int gc05a2_g_volatile_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;

	switch (ctrl->id) {
	default:
		ret = get_volatile_ext_ctrl(ctrl);
		break;
	}

	return ret;
}

static int try_ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct gc05a2 *gc05a2 = container_of(ctrl->handler, struct gc05a2, ctrls);
	struct i2c_client *client = v4l2_get_subdevdata(&gc05a2->sd);

	switch (ctrl->id) {
	default:
		dev_dbg(&client->dev, "[gc05a2] un-handle CMD: 0x%x (%s : %d)\n",
		        ctrl->id, __func__, __LINE__);
		break;
	}

	return ret;
}

static int gc05a2_try_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
	case V4L2_CID_ANALOGUE_GAIN:
//	case V4L2_CID_DIGITAL_GAIN:
	case V4L2_CID_VBLANK:
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
	case V4L2_CID_TEST_PATTERN:
		return 0;

	default:
		ret = try_ext_ctrl(ctrl);
		break;
	}

	return ret;
}


const struct v4l2_ctrl_ops gc05a2_ctrl_ops = {
	.g_volatile_ctrl = gc05a2_g_volatile_ctrl,
	.try_ctrl = gc05a2_try_ctrl,
	.s_ctrl = gc05a2_set_ctrl,
};

//============================================================
//============================================================
static struct v4l2_ctrl_config cfg_fd_ctrl = {
	.ops = &gc05a2_ctrl_ops,
	.id = V4L2_CID_MTK_FRAME_DESC,
	.name = "frame_des_ctrl",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_mbus_frame_desc)},
};

static int gc05a2_init_ext_controls(struct v4l2_ctrl_handler *ctrl_hdlr)
{
	v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_fd_ctrl, NULL);

	return 0;
}
//============================================================
//============================================================

static int gc05a2_start_streaming(struct gc05a2 *gc05a2)
{
	const struct gc05a2_mode *mode;
	const struct gc05a2_reg_list *reg_list;
	int link_freq_index;
	int ret;

	dev_info(gc05a2->dev, "%s ++\n", __func__);

	mutex_lock(&gc05a2->mutex);

	link_freq_index = gc05a2->cur_mode->link_freq_index;
	dev_info(gc05a2->dev, "----link_freq_index = %d ",
	         link_freq_index);

	reg_list = &link_freq_configs[link_freq_index].reg_list;
	ret = gc05a2_write_reg_list(gc05a2, reg_list);
	if (ret) {
		dev_err(gc05a2->dev, "could not sent common table %d\n", ret);
		goto error;
	}

	mode = gc05a2->cur_mode;
	dev_info(gc05a2->dev, "----write regtbl: mode(id:%d, WxH:%dx%d)",
            mode->mode_id,
            mode->width, mode->height);
	reg_list = &mode->reg_list;

	ret = gc05a2_write_reg_list(gc05a2,  reg_list);
	if (ret < 0) {
		dev_err(gc05a2->dev, "could not sent mode table %d\n", ret);
		goto error;
	}
	ret = __v4l2_ctrl_handler_setup(&gc05a2->ctrls);
	if (ret < 0) {
		dev_err(gc05a2->dev, "could not sync v4l2 controls\n");
		goto error;
	}

	ret = gc05a2_write_reg(gc05a2, GC05A2_STRAEMING_REG,
	                       GC05A2_REG_VALUE_08BIT, 1);
	if (ret < 0) {
		dev_err(gc05a2->dev, "write STRAEMING_REG failed: %d\n", ret);
		goto error;
	}


	mutex_unlock(&gc05a2->mutex);

	dev_info(gc05a2->dev, "%s --\n", __func__);

	return 0;

error:
	mutex_unlock(&gc05a2->mutex);
	return ret;
}

static int gc05a2_stop_streaming(struct gc05a2 *gc05a2)
{
	int ret;

	dev_info(gc05a2->dev, "%s ++\n", __func__);

	ret = gc05a2_write_reg(gc05a2, GC05A2_STRAEMING_REG,
	                       GC05A2_REG_VALUE_08BIT, 0);
	if (ret < 0)
		dev_err(gc05a2->dev, "could not sent stop streaming %d\n", ret);

	dev_info(gc05a2->dev, "%s --\n", __func__);

	return ret;
}

static int gc05a2_s_stream(struct v4l2_subdev *subdev, int enable)
{
	struct gc05a2 *gc05a2 = to_gc05a2(subdev);
	int ret;

	if (gc05a2->streaming == enable)
		return 0;

	if (enable) {
		ret = pm_runtime_resume_and_get(gc05a2->dev);
		if (ret < 0)
			return ret;

		ret = gc05a2_start_streaming(gc05a2);
		if (ret < 0)
			goto err_rpm_put;
	} else {
		ret = gc05a2_stop_streaming(gc05a2);
		if (ret < 0)
			goto err_rpm_put;
		pm_runtime_put(gc05a2->dev);
	}

	gc05a2->streaming = enable;
	return 0;

err_rpm_put:
	pm_runtime_put(gc05a2->dev);
	return ret;
}

static int gc05a2_g_mbus_config(struct v4l2_subdev *sd, unsigned int pad,
                                struct v4l2_mbus_config *config)
{
	config->type = V4L2_MBUS_CSI2_DPHY;
	config->bus.mipi_csi2.num_data_lanes = GC05A2_DATA_LANES;
	config->bus.mipi_csi2.flags = 0;
	return 0;
}

static int gc05a2_g_frame_interval(struct v4l2_subdev *subdev,
                                   struct v4l2_subdev_frame_interval *fival)
{
	struct gc05a2 *gc05a2 = to_gc05a2(subdev);

	fival->interval.numerator = 1;
	fival->interval.denominator = gc05a2->cur_mode->max_framerate / 10;

	return 0;
}

static int gc05a2_enum_frame_interval(struct v4l2_subdev *subdev,
                                      struct v4l2_subdev_state *sd_state,
                                      struct v4l2_subdev_frame_interval_enum *fie)
{
	const struct gc05a2_mode *mode;

	if (fie->index != 0)
		return -EINVAL;

	mode = v4l2_find_nearest_size(gc05a2_modes,
	                              ARRAY_SIZE(gc05a2_modes), width, height,
	                              fie->width, fie->height);

	fie->code = GC05A2_MBUS_CODE;
	fie->width = mode->width;
	fie->height = mode->height;
	fie->interval.numerator = 1;
	fie->interval.denominator = mode->max_framerate / 10;

	return 0;
}

static const struct v4l2_subdev_video_ops gc05a2_video_ops = {
	.s_stream = gc05a2_s_stream,
	.g_frame_interval = gc05a2_g_frame_interval,
	.s_frame_interval = gc05a2_g_frame_interval,
};

static const struct v4l2_subdev_pad_ops gc05a2_subdev_pad_ops = {
	.enum_mbus_code = gc05a2_enum_mbus_code,
	.enum_frame_size = gc05a2_enum_frame_size,
	.enum_frame_interval = gc05a2_enum_frame_interval,
	.get_fmt = gc05a2_get_format,
	.set_fmt = gc05a2_set_format,
	.get_selection = gc05a2_get_selection,
	.init_cfg = gc05a2_entity_init_cfg,
	.get_mbus_config = gc05a2_g_mbus_config,
};

static const struct v4l2_subdev_ops gc05a2_subdev_ops = {
	.core = &gc05a2_core_ops,
	.video = &gc05a2_video_ops,
	.pad = &gc05a2_subdev_pad_ops,
};

static const struct regmap_config sensor_regmap_config = {
	.reg_bits = 16,
	.val_bits = 16,
	.cache_type = REGCACHE_RBTREE,
};

static int gc05a2_get_regulators(struct device *dev, struct gc05a2 *gc05a2)
{
	unsigned int i;

	for (i = 0; i < GC05A2_NUM_SUPPLIES; i++)
		gc05a2->supplies[i].supply = gc05a2_supply_name[i];

	return devm_regulator_bulk_get(dev, GC05A2_NUM_SUPPLIES,
	                               gc05a2->supplies);
}

static int gc05a2_parse_fwnode(struct device *dev)
{
	struct fwnode_handle *endpoint;
	struct v4l2_fwnode_endpoint bus_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	unsigned int i, j;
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

	if (!bus_cfg.nr_of_link_frequencies) {
		dev_err(dev, "no link frequencies defined");
		ret = -EINVAL;
		goto done;
	}

	for (i = 0; i < ARRAY_SIZE(link_freq_menu_items); i++) {
		for (j = 0; j < bus_cfg.nr_of_link_frequencies; j++) {
			if (link_freq_menu_items[i] == bus_cfg.link_frequencies[j])
				break;
		}

		if (j == bus_cfg.nr_of_link_frequencies) {
			dev_err(dev, "no link frequency %lld supported, please check DT",
			        link_freq_menu_items[i]);
			ret = -EINVAL;
			goto done;
		}
	}

done:
	v4l2_fwnode_endpoint_free(&bus_cfg);
	fwnode_handle_put(endpoint);
	return ret;
}

static int __maybe_unused gc05a2_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a2 *gc05a2 = to_gc05a2(sd);

	if (gc05a2->streaming)
		gc05a2_stop_streaming(gc05a2);

	return 0;
}

static int __maybe_unused gc05a2_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a2 *gc05a2 = to_gc05a2(sd);
	int ret;

	if (gc05a2->streaming) {
		ret = gc05a2_start_streaming(gc05a2);
		if (ret)
			goto error;
	}

	return 0;

error:
	gc05a2_stop_streaming(gc05a2);
	gc05a2->streaming = 0;
	return ret;
}

static int gc05a2_init_controls(struct gc05a2 *gc05a2)
{
	struct v4l2_ctrl_handler *ctrl_hdlr;
	s64 exposure_max, h_blank;
	int ret;

	ctrl_hdlr = &gc05a2->ctrls;
	ret = v4l2_ctrl_handler_init(ctrl_hdlr, 10);
	if (ret)
		return ret;

	ctrl_hdlr->lock = &gc05a2->mutex;

	gc05a2->link_freq = v4l2_ctrl_new_int_menu(ctrl_hdlr, &gc05a2_ctrl_ops,
	                    V4L2_CID_LINK_FREQ,
	                    ARRAY_SIZE(link_freq_menu_items) - 1,
	                    0, link_freq_menu_items);
	if (gc05a2->link_freq)
		gc05a2->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	gc05a2->pixel_rate = v4l2_ctrl_new_std(ctrl_hdlr, &gc05a2_ctrl_ops,
	                      V4L2_CID_PIXEL_RATE, 0,
	                      to_pixel_rate(GC05A2_LINK_FREQ_448MHZ_CFG),
	                      1,
	                      to_pixel_rate(GC05A2_LINK_FREQ_448MHZ_CFG));

	gc05a2->vblank = v4l2_ctrl_new_std(&gc05a2->ctrls, &gc05a2_ctrl_ops,
	                                   V4L2_CID_VBLANK,
	                                   gc05a2->cur_mode->vts_min -
	                                   gc05a2->cur_mode->height,
	                                   GC05A2_VTS_MAX -
	                                   gc05a2->cur_mode->height, 1,
	                                   gc05a2->cur_mode->vts_def -
	                                   gc05a2->cur_mode->height);

	h_blank = gc05a2->cur_mode->hts - gc05a2->cur_mode->width;
	gc05a2->hblank = v4l2_ctrl_new_std(&gc05a2->ctrls, &gc05a2_ctrl_ops,
	                                   V4L2_CID_HBLANK, h_blank, h_blank, 1,
	                                   h_blank);
	if (gc05a2->hblank)
		gc05a2->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_std(&gc05a2->ctrls, &gc05a2_ctrl_ops, V4L2_CID_ANALOGUE_GAIN,
	                  GC05A2_AGAIN_MIN, GC05A2_AGAIN_MAX,
	                  GC05A2_AGAIN_STEP, GC05A2_AGAIN_MIN);

	exposure_max = gc05a2->cur_mode->vts_def - GC05A2_EXP_MARGIN;
	gc05a2->exposure = v4l2_ctrl_new_std(ctrl_hdlr, &gc05a2_ctrl_ops,
	                                     V4L2_CID_EXPOSURE,
	                                     GC05A2_EXP_MIN, exposure_max,
	                                     GC05A2_EXP_STEP,
	                                     exposure_max);

	v4l2_ctrl_new_std_menu_items(ctrl_hdlr, &gc05a2_ctrl_ops,
	                             V4L2_CID_TEST_PATTERN,
	                             ARRAY_SIZE(gc05a2_test_pattern_menu) - 1,
	                             0, 0, gc05a2_test_pattern_menu);

	v4l2_ctrl_new_std(&gc05a2->ctrls, &gc05a2_ctrl_ops,
	                  V4L2_CID_HFLIP, 0, 1, 1, 0);

	v4l2_ctrl_new_std(&gc05a2->ctrls, &gc05a2_ctrl_ops,
	                  V4L2_CID_VFLIP, 0, 1, 1, 0);

	if (ctrl_hdlr->error)
		return ctrl_hdlr->error;

	gc05a2->sd.ctrl_handler = ctrl_hdlr;

	return 0;

}



static int gc05a2_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct gc05a2 *gc05a2;
	int ret;

	dev_info(dev, "--- %s +", __func__);

	ret = gc05a2_parse_fwnode(dev);
	if (ret)
		return ret;

	gc05a2 = devm_kzalloc(dev, sizeof(*gc05a2), GFP_KERNEL);
	if (!gc05a2)
		return -ENOMEM;

	gc05a2->dev = dev;

	gc05a2->xclk = devm_clk_get(dev, NULL);
	if (IS_ERR(gc05a2->xclk)) {
		dev_err(dev, "could not get xclk\n");
		return PTR_ERR(gc05a2->xclk);
	}

	ret = clk_set_rate(gc05a2->xclk, GC05A2_DEFAULT_CLK_FREQ);
	if (ret) {
		dev_err(dev, "could not set xclk frequency\n");
		return ret;
	}

	ret = gc05a2_get_regulators(dev, gc05a2);
	if (ret < 0) {
		dev_err(dev, "cannot get regulators\n");
		return ret;
	}

	gc05a2->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(gc05a2->enable_gpio)) {
		dev_err(dev, "cannot get enable gpio\n");
		return PTR_ERR(gc05a2->enable_gpio);
	}

//	gc05a2->regmap = devm_regmap_init_i2c(client, &sensor_regmap_config);
//	if (IS_ERR(gc05a2->regmap)) {
//		dev_err(dev, "regmap init failed\n");
//		return PTR_ERR(gc05a2->regmap);
//	}

	v4l2_i2c_subdev_init(&gc05a2->sd, client, &gc05a2_subdev_ops);

	gc05a2_power_on(gc05a2->dev);

	ret = gc05a2_identify_module(gc05a2);
	if (ret) {
		dev_err(&client->dev, "failed to find sensor: %d\n", ret);
        gc05a2_power_off(gc05a2->dev);
		return ret;
	}

	mutex_init(&gc05a2->mutex);
	gc05a2->cur_mode = &gc05a2_modes[0];

	ret = gc05a2_init_controls(gc05a2);
	if (ret) {
		dev_err(&client->dev, "failed to init controls: %d", ret);
		goto free_ctrl;
	}

	gc05a2->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	gc05a2->pad.flags = MEDIA_PAD_FL_SOURCE;
	gc05a2->sd.dev = &client->dev;
	gc05a2->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	// Init ExtCMD
	ret = gc05a2_init_ext_controls(&gc05a2->ctrls);
	if (ret) {
		dev_err(&client->dev, "failed to init controls: %d", ret);
		goto free_ctrl;
	}

	dev_dbg(&client->dev, "gc05a2->sd.name: %s, dev->of_node->name: %s\n",
	        gc05a2->sd.name, dev->of_node->name);
	if (V4L2_SUBDEV_NAME_SIZE - strlen(gc05a2->sd.name) - 2
	    < strlen(dev->of_node->name)) {
		dev_err(&client->dev,
		        "the string length of (sd.name + of_node->name) is too long.\n");
		return -EINVAL;
	}
	strncat(gc05a2->sd.name, " ", 1);
	strncat(gc05a2->sd.name, dev->of_node->name,
	        V4L2_SUBDEV_NAME_SIZE - strlen(gc05a2->sd.name) - 2);
	dev_dbg(&client->dev, "after: gc05a2->sd.name: %s\n", gc05a2->sd.name);


	ret = media_entity_pads_init(&gc05a2->sd.entity, 1, &gc05a2->pad);
	if (ret < 0) {
		dev_err(dev, "could not register media entity\n");
		goto free_ctrl;
	}


	ret = v4l2_async_register_subdev_sensor(&gc05a2->sd);
	if (ret < 0) {
		dev_err(dev, "could not register v4l2 device\n");
		goto free_entity;
	}

	pm_runtime_set_active(gc05a2->dev);
	pm_runtime_enable(gc05a2->dev);
	pm_runtime_idle(gc05a2->dev);

	dev_info(dev, "--- %s -", __func__);

	return 0;

free_entity:
	media_entity_cleanup(&gc05a2->sd.entity);
free_ctrl:
	mutex_destroy(&gc05a2->mutex);
	v4l2_ctrl_handler_free(&gc05a2->ctrls);
	pm_runtime_disable(gc05a2->dev);

	return ret;
}

static void gc05a2_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a2 *gc05a2 = to_gc05a2(sd);

	v4l2_async_unregister_subdev(&gc05a2->sd);
	media_entity_cleanup(&gc05a2->sd.entity);
	v4l2_ctrl_handler_free(&gc05a2->ctrls);

	pm_runtime_disable(&client->dev);
	pm_runtime_set_suspended(&client->dev);

	mutex_destroy(&gc05a2->mutex);

	return;
}

static const struct of_device_id gc05a2_of_match[] = {
	{ .compatible = "GalaxyCore,gc05a2" },
	{ }
};
MODULE_DEVICE_TABLE(of, gc05a2_of_match);

static const struct dev_pm_ops gc05a2_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(gc05a2_suspend, gc05a2_resume)
	SET_RUNTIME_PM_OPS(gc05a2_power_off, gc05a2_power_on, NULL)
};

static struct i2c_driver gc05a2_i2c_driver = {
	.driver = {
		.of_match_table = gc05a2_of_match,
		.pm = &gc05a2_pm_ops,
		.name  = "gc05a2",
	},
	.probe_new  = gc05a2_probe,
	.remove = gc05a2_remove,
};

module_i2c_driver(gc05a2_i2c_driver);

MODULE_DESCRIPTION("GalaxyCore gc05a2 Camera driver");
MODULE_AUTHOR("Zhi Mao <zhi.mao@mediatek.com>");
MODULE_LICENSE("GPL v2");
