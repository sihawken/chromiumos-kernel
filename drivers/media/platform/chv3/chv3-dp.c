// SPDX-License-Identifier: GPL-2.0+
/*
 * Driver for Chameleon v3 framebuffer
 *
 * Copyright 2022 Google LLC.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>

#include <linux/dma-mapping.h>
#include <linux/interrupt.h>

#include "btc_dprx_syslib_src/btc_dprx_syslib.h"
#include "btc_dprx_syslib_src/btc_cpu.h"

#include <linux/delay.h> // HACK

#include "chv3-core.h"

#define MODULE_NAME	"chv3-dp"

#define DP_RX_IRQ_ID 4
#define DP_RX_IRQ 0
#define DP_RX_MAX_NUM_OF_STREAMS 4
#define MST_SUPPORT 1

/* Application parameters */
#define BITEC_RX_LQA_SUPPORT 0
#define BITEC_RX_FAST_LT_SUPPORT 0

BYTE dp_edid[256] = {
	0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x0e, 0xd4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x10, 0x14, 0x01, 0x03, 0x80, 0x64, 0x3d, 0x00, 0x8a, 0xee, 0x95, 0xa3, 0x54, 0x4c, 0x99, 0x26,
	0x0f, 0x50, 0x54, 0xa5, 0x4e, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
	0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02, 0x3a, 0x80, 0x18, 0x71, 0x38, 0x2d, 0x40, 0x58, 0x2c,
	0x45, 0x00, 0x3f, 0x43, 0x21, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0xfd, 0x00, 0x18, 0x55, 0x0f,
	0x50, 0x10, 0x00, 0x0a, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0xfc, 0x00, 0x43,
	0x56, 0x54, 0x20, 0x54, 0x56, 0x20, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf0,
	0x02, 0x03, 0x23, 0x74, 0x4f, 0x90, 0x05, 0x04, 0x03, 0x07, 0x02, 0x06, 0x01, 0x1f, 0x14, 0x13,
	0x12, 0x16, 0x11, 0x15, 0x23, 0x09, 0x07, 0x03, 0x83, 0x01, 0x00, 0x00, 0x66, 0x03, 0x0c, 0x00,
	0x10, 0x00, 0x80, 0x01, 0x1d, 0x00, 0xbc, 0x52, 0xd0, 0x1e, 0x20, 0xb8, 0x28, 0x55, 0x40, 0xc4,
	0x8e, 0x21, 0x00, 0x00, 0x1e, 0x01, 0x1d, 0x80, 0xd0, 0x72, 0x1c, 0x16, 0x20, 0x10, 0x2c, 0x25,
	0x80, 0xc4, 0x8e, 0x21, 0x00, 0x00, 0x9e, 0x8c, 0x0a, 0xd0, 0x8a, 0x20, 0xe0, 0x2d, 0x10, 0x10,
	0x3e, 0x96, 0x00, 0x13, 0x8e, 0x21, 0x00, 0x00, 0x18, 0x8c, 0x0a, 0xd0, 0x90, 0x20, 0x40, 0x31,
	0x20, 0x0c, 0x40, 0x55, 0x00, 0x13, 0x8e, 0x21, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa5,
};

/*
BYTE dp_edid[256] =
{
	0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,
	0x34,0xA9,0x96,0xA2,0x01,0x01,0x01,0x01,
	0x00,0x17,0x01,0x03,0x80,0x80,0x48,0x78,
	0x0A,0xDA,0xFF,0xA3,0x58,0x4A,0xA2,0x29,
	0x17,0x49,0x4B,0x21,0x08,0x00,0x31,0x40,
	0x45,0x40,0x61,0x40,0x81,0x80,0x01,0x01,
	0x01,0x01,0x01,0x01,0x01,0x01,0x08,0xE8,
	0x00,0x30,0xF2,0x70,0x5A,0x80,0xB0,0x58,
	0x8A,0x00,0xBA,0x88,0x21,0x00,0x00,0x1E,
	0x02,0x3A,0x80,0x18,0x71,0x38,0x2D,0x40,
	0x58,0x2C,0x45,0x00,0xBA,0x88,0x21,0x00,
	0x00,0x1E,0x00,0x00,0x00,0xFC,0x00,0x50,
	0x61,0x6E,0x61,0x73,0x6F,0x6E,0x69,0x63,
	0x2D,0x54,0x56,0x0A,0x00,0x00,0x00,0xFD,
	0x00,0x17,0x3D,0x0F,0x88,0x3C,0x00,0x0A,
	0x20,0x20,0x20,0x20,0x20,0x20,0x01,0xA0,
	0x02,0x03,0x4F,0xF0,0x57,0x1F,0x10,0x14,
	0x05,0x20,0x21,0x22,0x13,0x04,0x12,0x03,
	0x16,0x07,0x60,0x61,0x5D,0x5E,0x5F,0x65,
	0x66,0x62,0x63,0x64,0x23,0x09,0x07,0x01,
	0x7E,0x03,0x0C,0x00,0x40,0x00,0xB8,0x3C,
	0x2F,0xC8,0x90,0x01,0x02,0x03,0x04,0x81,
	0x41,0x01,0x9C,0x06,0x16,0x08,0x00,0x18,
	0x00,0x96,0xA6,0x98,0x00,0xA8,0x00,0x67,
	0xD8,0x5D,0xC4,0x01,0x78,0x80,0x03,0xE2,
	0x00,0x4B,0xE4,0x0F,0x00,0x60,0x0C,0x56,
	0x5E,0x00,0xA0,0xA0,0xA0,0x29,0x50,0x30,
	0x20,0x35,0x00,0xBA,0x88,0x21,0x00,0x00,
	0x1A,0x66,0x21,0x56,0xAA,0x51,0x00,0x1E,
	0x30,0x46,0x8F,0x33,0x00,0xBA,0x88,0x21,
	0x00,0x00,0x1E,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5F
};
*/
int dp_edid_blocks = 2;

struct chv3_dp {
	struct device *dev;
	void __iomem *iobase;
	void __iomem *iobase_irq;
};

void write_dpcd(int mst)
{
	BYTE data[256];
	// Core capabilities (defined in QSYS and ported to system.h)
	unsigned int rx_link_rate = 30;
	unsigned int rx_lane_count = 4;

	// Set the capabilities
	data[0]	= 0x14; // DPCD_ADDR_DPCD_REV
	data[1]	= rx_link_rate; // DPCD_ADDR_MAX_LINK_RATE
	data[2]	= 0x80 | (BITEC_RX_LQA_SUPPORT << 5) | rx_lane_count; // DPCD_ADDR_MAX_LANE_COUNT
	if (rx_link_rate >= 0x14)
		data[2]	|= 0x40; // Set TPS3_SUPPORTED
	data[3]	= 0x81 | (BITEC_RX_FAST_LT_SUPPORT << 6); // DPCD_ADDR_MAX_DOWNSPREAD
	data[4]	= 0x01; // DPCD_ADDR_NORP
	data[5]	= 0x01; // DPCD_ADDR_DOWNSTREAMPORT_PRESENT
	data[6]	= 0x01; // DPCD_ADDR_MAIN_LINK_CHANNEL_CODING
	data[7]	= 0x80; // DPCD_ADDR_DOWN_STREAM_PORT_COUNT or 0x81?
	if (mst)
		data[8]	= 0x00; // DPCD_ADDR_RECEIVE_PORT0_CAP_0
	else
		data[8]	= 0x02;
	data[9]	= 0x00; // DPCD_ADDR_RECEIVE_PORT0_CAP_1
	data[10] = 0x06; // DPCD_ADDR_RECEIVE_PORT1_CAP_0 (set to 0 if Audio not supported)
	data[11] = 0x00; // DPCD_ADDR_RECEIVE_PORT1_CAP_1
	data[12] = 0x00; // DPCD_ADDR_I2C_SPEED
	data[13] = 0x00; // DPCD_ADDR_EDP_CONFIGURATION_CAP
	data[14] = 0x00; // DPCD_ADDR_TRAINING_AUX_RD_INTERVAL
	if (rx_link_rate >= 0x1E)
		data[14] = 0x80; // enable EXTENDED_RECEIVER_CAPABILITY_FIELD_PRESENT
	data[15] = 0x00; // DPCD_ADDR_ADAPTER_CAP
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_DPCD_REV, 16, data);

	// Set the Extended capabilities (for DP 1.3)
	data[0]	= 0x14; // DPCD_ADDR_DPCD_REV for DP 1.3
	data[1]	= rx_link_rate; // DPCD_ADDR_MAX_LINK_RATE for DP 1.3
	data[5]	= 0x01; // DPCD_ADDR_DOWNSTREAMPORT_PRESENT for DP 1.3
	data[16] = 0x00; // DPCD_ADDR_DPRX_FEATURE_ENUMERATION_LIST
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_EXTENDED_CAPAB_FIELD, 17, data);

	data[0]	= 0x00; // DPCD_ADDR_FAUX_CAP
	if (mst)
		data[1]	= 0x01; // DPCD_ADDR_MST_CAP
	else
		data[1]	= 0x00; // DPCD_ADDR_MST_CAP
	data[2]	= 0x00; // DPCD_ADDR_N_OF_AUDIO_ENDPOINTS or 0x01?
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_FAUX_CAP, 3, data);

	// Set GUID (all zeros)
	memset(data, 0, 16);
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_GUID, 16, data);

	// Set Link Configuration
	data[0]	= 0x06; // DPCD_ADDR_LINK_BW_SET
	data[1]	= 0x01; // DPCD_ADDR_LANE_COUNT_SET
	data[2]	= 0x00; // DPCD_ADDR_TRAINING_PATTERN_SET
	data[3]	= 0x00; // DPCD_ADDR_TRAINING_LANE0_SET
	data[4]	= 0x00; // DPCD_ADDR_TRAINING_LANE1_SET
	data[5]	= 0x00; // DPCD_ADDR_TRAINING_LANE2_SET
	data[6]	= 0x00; // DPCD_ADDR_TRAINING_LANE3_SET
	data[7]	= 0x00; // DPCD_ADDR_DOWNSPREAD_CTRL
	data[8]	= 0x01; // DPCD_ADDR_MAIN_LINK_CHANNEL_CODING_SET
	data[9]	= 0x00; // DPCD_ADDR_I2C_SPEED1
	data[10] = 0x00; // DPCD_ADDR_EDP_CONFIGURATION_SET
	data[11] = 0x00; // DPCD_ADDR_LINK_QUAL_LANE0_SET
	data[12] = 0x00; // DPCD_ADDR_LINK_QUAL_LANE1_SET
	data[13] = 0x00; // DPCD_ADDR_LINK_QUAL_LANE2_SET
	data[14] = 0x00; // DPCD_ADDR_LINK_QUAL_LANE3_SET
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_LINK_BW_SET, 15, data);

	data[0]	= 0x00; // DPCD_ADDR_TRAINING_LANE0_1_SET2
	data[1]	= 0x00; // DPCD_ADDR_TRAINING_LANE2_3_SET2
	data[2]	= 0x00; // DPCD_ADDR_MSTM_CTRL
	data[3]	= 0x00; // DPCD_ADDR_AUDIO_DELAY0
	data[4]	= 0x00; // DPCD_ADDR_AUDIO_DELAY1
	data[5]	= 0x00; // DPCD_ADDR_AUDIO_DELAY2
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_TRAINING_LANE0_1_SET2, 6, data);

	// Set payload allocate
	data[0]	= 0x00; // DPCD_ADDR_PAYLOAD_ALLOCATE_SET
	data[1]	= 0x00; // DPCD_ADDR_PAYLOAD_ALLOCATE_START_TSLOT
	data[2]	= 0x00; // DPCD_ADDR_PAYLOAD_ALLOCATE_TSLOT_COUNT
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_PAYLOAD_ALLOCATE_SET, 3, data);

	// Set Link Status
	data[0]	= 0x01; // DPCD_ADDR_SINK_COUNT
	data[1]	= 0x00; // DPCD_ADDR_DEVICE_SERVICE_IRQ_VECTOR
	data[2]	= 0x00; // DPCD_ADDR_LANE0_1_STATUS
	data[3]	= 0x00; // DPCD_ADDR_LANE2_3_STATUS
	data[4]	= 0x00; // DPCD_ADDR_LANE_ALIGN_STATUS_UPDATED
	data[5]	= 0x00; // DPCD_ADDR_SINK_STATUS
	data[6]	= 0x00; // DPCD_ADDR_ADJUST_REQUEST_LANE0_1
	data[7]	= 0x00; // DPCD_ADDR_ADJUST_REQUEST_LANE2_3
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_SINK_COUNT, 8, data);

	// Set VC payload table
	data[0]	= 0x00;
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_PAYLOAD_TABLE_UPDATE_STATUS, 1, data);

	memset(data, 0, 63);
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_VC_PAYLOAD_ID_SLOT_1, 63, data);

	// Set Source-specific locations
	memset(data, 0x00, 16);
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_SOURCE_IEEE_OUI_0, 16, data);

	// Set Sink-specific locations
	data[0]	= 0x00; // DPCD_ADDR_SINK_IEEE_OUI_0
	data[1]	= 0x1B; // DPCD_ADDR_SINK_IEEE_OUI_1
	data[2]	= 0xC5; // DPCD_ADDR_SINK_IEEE_OUI_2
	data[3]	= 'I'; // Device identification string
	data[4]	= 'N';
	data[5]	= 'T';
	data[6]	= 'E';
	data[7]	= 'L';
	data[8]	= 0x00;
	data[9]	= 0x12; // HW revision
	data[10] = 0x01; // SW major revision
	data[11] = 0x02; // SW minor revision
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_SINK_IEEE_OUI_0, 12, data);

	// Set Branch-specific locations
	data[0]	= 0x00; // DPCD_ADDR_BRANCH_IEEE_OUI_0
	data[1]	= 0x00; // DPCD_ADDR_BRANCH_IEEE_OUI_0
	data[2]	= 0x00; // DPCD_ADDR_BRANCH_IEEE_OUI_0
	data[3]	= 0x00; // Device identification string
	data[4]	= 0x00;
	data[5]	= 0x00;
	data[6]	= 0x00;
	data[7]	= 0x00;
	data[8]	= 0x00;
	data[9]	= 0x00; // HW revision
	data[10] = 0x00; // SW major revision
	data[11] = 0x00; // SW minor revision
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_BRANCH_IEEE_OUI_0, 12, data);

	// Set ESI
	data[0]	= 0x01; // DPCD_ADDR_SINK_COUNT_ESI
	data[1]	= 0x00; // DPCD_ADDR_DEVICE_SERVICE_IRQ_VECTOR_ESI0
	data[2]	= 0x00; // DPCD_ADDR_DEVICE_SERVICE_IRQ_VECTOR_ESI1
	data[3]	= 0x00; // DPCD_ADDR_LINK_SERVICE_IRQ_VECTOR_ESI0
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_SINK_COUNT_ESI, 4, data);

	// Set various locations
	data[0]	= 0x01; // DPCD_ADDR_SET_POWER_STATE
	btc_dprx_dpcd_gpu_access(0, 1, DPCD_ADDR_SET_POWER_STATE, 1, data);
}

static void dp_handle_cmd(struct chv3_dp *dp)
{
	BYTE cmd, length;
	unsigned address;
	BYTE data[16];

	if (IORD(dp->iobase, DPRX_REG_AUX_STATUS) & (1 << 31)) {
		btc_dprx_aux_get_request(0, &cmd, &address, &length, data);
		btc_dprx_aux_handler(0, cmd, address, length, data);
	}
	btc_dprx_syslib_monitor();
}

static irqreturn_t dp_isr(int irq, void *data)
{
	struct chv3_dp *dp = data;
	unsigned int clr;

	clr = readl(dp->iobase_irq + 0xc);
	dp_handle_cmd(dp);
	writel(clr, dp->iobase_irq + 0xc);

	return IRQ_HANDLED;
}

static int dp_get_edid_blocks(void *data, int *blocks, int index)
{
	*blocks = dp_edid_blocks;
	return 0;
}

static int dp_get_edid(void *data, u8 *edid, int start_block, int *blocks, int index)
{
	int end_block = start_block + *blocks;

	if (start_block > dp_edid_blocks)
		return -EINVAL;
	if (end_block > dp_edid_blocks) {
		end_block = dp_edid_blocks;
		*blocks = end_block - start_block;
	}

	memcpy(edid, dp_edid + start_block * 128, *blocks * 128);

	return 0;
}

static int dp_set_edid(void *data, u8 *edid, int blocks, int index)
{
	if (blocks * 128 > sizeof(dp_edid))
		return -EINVAL;
	dp_edid_blocks = blocks;
	memcpy(dp_edid, edid, blocks * 128);
	return btc_dprx_edid_set(0, index, dp_edid, blocks);
}

static int dp_set_stream(void *data, int val)
{
	btc_dprx_hpd_set(0, val);
	return 0;
}

static struct chv3_backend_cbs dp_backend_cbs = {
	.get_edid_blocks = dp_get_edid_blocks,
	.get_edid = dp_get_edid,
	.set_edid = dp_set_edid,
	.set_stream = dp_set_stream,
};

static int dp_probe(struct platform_device *pdev)
{
	struct chv3_dp *dp;
	struct chv3_backend backend;
	const char *backend_name;
	int irq;
	int res;
	int i;

	dp = devm_kzalloc(&pdev->dev, sizeof(*dp), GFP_KERNEL);
	if (!dp)
		return -ENOMEM;
	dp->dev = &pdev->dev;
	platform_set_drvdata(pdev, dp);

	res = of_property_read_string(dp->dev->of_node, "backend-name", &backend_name);
	if (!res) {
		backend.cbs = &dp_backend_cbs;
		backend.data = dp;
		chv3_register_backend(backend_name, &backend);
		dev_info(dp->dev, "registered as %s\n", backend_name);
	}

	/* map register space */
	dp->iobase = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(dp->iobase))
		return -ENOMEM;

	dp->iobase_irq = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(dp->iobase_irq))
		return -ENOMEM;

	/* setup interrupts */
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return -ENXIO;
	res = devm_request_irq(dp->dev, irq, dp_isr, 0, MODULE_NAME, dp);
	if (res)
		return res;
	writel(1, dp->iobase_irq + 8);

	res = btc_dprx_syslib_add_rx(0,
				     (unsigned)dp->iobase,
				     DP_RX_IRQ_ID,
				     DP_RX_IRQ,
				     DP_RX_MAX_NUM_OF_STREAMS,
				     0);
	if (res)
		return -EIO;

	res = btc_dprx_syslib_init();
	if (res)
		return -EIO;

	btc_dprx_hpd_set(0, 0);

	write_dpcd(MST_SUPPORT);

	for (i = 0; i < DP_RX_MAX_NUM_OF_STREAMS; i++) {
		res = btc_dprx_edid_set(0, i, dp_edid, sizeof(dp_edid)/128);

		if (res)
			dev_info(dp->dev, "Failed to set EDID on stream %d\n", i);
	}

	BTC_DPRX_ENABLE_IRQ(0);

	btc_dprx_hpd_set(0, 1);

	dev_info(dp->dev, "probed\n");

	return 0;
}

static int dp_remove(struct platform_device *pdev)
{
	struct chv3_dp *dp = platform_get_drvdata(pdev);

	dev_info(dp->dev, "removed\n");
	return 0;
}

static const struct of_device_id dp_match_table[] = {
	{ .compatible = "google,chv3-dp" },
	{ },
};

static struct platform_driver dp_platform_driver = {
	.probe = dp_probe,
	.remove = dp_remove,
	.driver = {
		.name = MODULE_NAME,
		.of_match_table = dp_match_table,
	},
};

module_platform_driver(dp_platform_driver);

MODULE_LICENSE("GPL");
