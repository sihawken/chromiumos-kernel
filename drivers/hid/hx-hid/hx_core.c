// SPDX-License-Identifier: GPL-2.0
/*  Himax Driver Code for Common IC to simulate HID
 *
 *  Copyright (C) 2023 Himax Corporation.
 *
 *  This software is licensed under the terms of the GNU General Public
 *  License version 2,  as published by the Free Software Foundation,  and
 *  may be copied,  distributed,  and modified under those terms.
 *
 *  This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#include "hx_ic_core.h"
#include "hx_plat.h"
#include "hx_hid.h"
#include "hx_inspect.h"
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/errno.h>

bool debug_flag;
uint8_t *g_xfer_data;
struct himax_ts_data *g_himax_ts;
struct himax_ic_data *g_hx_ic_data;
struct himax_report_data *g_hx_touch_data;
struct himax_core_fp g_core_fp;
uint8_t HX_HW_RESET_ACTIVATE;

static uint32_t g_module_ref_cnt;
static int probe_fail_flag;
#if defined(WGP_SUPPORT)
static	uint8_t p_id[8];
#define READ_VAR_BIT(var, nb)			(((var) >> (nb)) & 0x1)
#endif

uint8_t HX_PROC_SEND_FLAG;

bool ic_boot_done;

struct hx_bin_desc_t g_fw_bin_desc;

#if !defined(__HIMAX_MOD__)
static struct time_var g_deferred_start;
static unsigned int g_ic_det_delay;
#endif

#if defined(HX_SMART_WAKEUP)
#define HIMAX_PROC_SMWP_FILE "SMWP"
struct proc_dir_entry *himax_proc_SMWP_file;
#define HIMAX_PROC_GESTURE_FILE "GESTURE"
struct proc_dir_entry *himax_proc_GESTURE_file;
uint8_t HX_SMWP_EN;

#define GEST_SUP_NUM 26
/* Setting cust key define (DF = double finger) */
/* {Double Tap, Up, Down, Left, Right, C, Z, M,
 *	O, S, V, W, e, m, @, (reserve),
 *	Finger gesture, ^, >, <, f(R), f(L), Up(DF), Down(DF),
 *	Left(DF), Right(DF)}
 */
uint8_t gest_event[GEST_SUP_NUM] = {
	0x80, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
	0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
	0x81, 0x1D, 0x2D, 0x3D, 0x1F, 0x2F, 0x51, 0x52,
	0x53, 0x54};

/*gest_event mapping to gest_key_def*/
uint16_t gest_key_def[GEST_SUP_NUM] = {
	HX_KEY_DOUBLE_CLICK, HX_KEY_UP, HX_KEY_DOWN, HX_KEY_LEFT,
	HX_KEY_RIGHT,	HX_KEY_C, HX_KEY_Z, HX_KEY_M,
	HX_KEY_O, HX_KEY_S, HX_KEY_V, HX_KEY_W,
	HX_KEY_E, HX_KEY_LC_M, HX_KEY_AT, HX_KEY_RESERVE,
	HX_KEY_FINGER_GEST,	HX_KEY_V_DOWN, HX_KEY_V_LEFT, HX_KEY_V_RIGHT,
	HX_KEY_F_RIGHT,	HX_KEY_F_LEFT, HX_KEY_DF_UP, HX_KEY_DF_DOWN,
	HX_KEY_DF_LEFT,	HX_KEY_DF_RIGHT};

uint8_t *wake_event_buffer;
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
bool g_boot_upgrade_flag;
const struct firmware *hxfw;
int g_i_FW_VER;
int g_i_CFG_VER;
int g_i_CID_MAJ; /*GUEST ID*/
int g_i_CID_MIN; /*VER for GUEST*/
#if defined(HX_ZERO_FLASH)
int g_f_0f_updat;
uint8_t *g_update_cfg_buf;
#endif
#define FW_EXT_NAME(FWNAME)	FWNAME".bin"
char *g_fw_boot_upgrade_name = FW_EXT_NAME(BOOT_UPGRADE_FWNAME);
#if defined(HX_ZERO_FLASH)
char *g_fw_mp_upgrade_name = MPAP_FWNAME;
#endif
#endif

#if defined(HX_EXCP_RECOVERY)
int32_t HX_EXCP_RESET_ACTIVATE;
int32_t hx_EB_event_flag;
int32_t hx_EC_event_flag;
#if defined(HW_ED_EXCP_EVENT)
int32_t hx_EE_event_flag;
EXPORT_SYMBOL(hx_EE_event_flag);
#else
int32_t hx_ED_event_flag;
#endif
int32_t g_zero_event_count;
#endif

int himax_chip_resume(struct himax_ts_data *ts);

#if !defined(__HIMAX_MOD__)
// calculate time diff and return as milliseconds
static unsigned int time_diff(struct time_var *start, struct time_var *end)
{
	unsigned int diff = 0;

	diff = (end->tv_sec - start->tv_sec) * 1000;
	diff += (end->time_var_fine - start->time_var_fine) / time_var_fine_unit;

	return diff;
}
#endif

static int himax_ts_work_status(struct himax_ts_data *ts)
{
	/* 1: normal, 2:SMWP */
	int result = HX_REPORT_COORD_RAWDATA;

#if defined(HX_SMART_WAKEUP)
	if (atomic_read(&ts->suspend_mode)
	&& (ts->SMWP_enable)
	&& (!g_hx_touch_data->diag_cmd))
		result = HX_REPORT_SMWP_EVENT;
#endif
	/* I("Now Status is %d", result); */
	return result;
}

/* start himax_touch_get */
static int himax_touch_get(struct himax_ts_data *ts, uint8_t *buf,
		int ts_path)
{
	uint32_t read_size = 0;
	int ts_status = 0;

	switch (ts_path) {
	/*normal*/
	case HX_REPORT_COORD:
	case HX_REPORT_COORD_RAWDATA:
		read_size = g_hx_touch_data->touch_all_size;
		break;
#if defined(HX_SMART_WAKEUP)
	/*SMWP*/
	case HX_REPORT_SMWP_EVENT:
		__pm_wakeup_event(ts->ts_SMWP_wake_lock, TS_WAKE_LOCK_TIMEOUT);
		msleep(20);

		read_size = g_hx_touch_data->event_size;
		break;
#endif
	default:
		break;
	}
	// read_size = le16_to_cpu(ts->hid_desc.max_input_length) * 2;
	// I("read_size=%d", read_size);

	if (read_size == 0) {
		E("Read size fault!");
		ts_status = HX_TS_GET_DATA_FAIL;
	} else {
		if (!g_core_fp.fp_read_event_stack(buf, read_size)) {
			E("can't read data from chip!");
			ts_status = HX_TS_GET_DATA_FAIL;
		}
	}

	return ts_status;
}

/* start error_control*/
static int himax_checksum_cal(const struct himax_ts_data *ts, uint8_t *buf,
		int ts_path)
{
	uint16_t check_sum_cal = 0;
	int32_t	i = 0;
	int length = 0;
	int zero_cnt = 0;
	int ret_val = HX_TS_NORMAL_END;

	/* Normal */
	switch (ts_path) {
	case HX_REPORT_COORD:
	case HX_REPORT_COORD_RAWDATA:
		length = g_hx_touch_data->touch_info_size;
		break;
#if defined(HX_SMART_WAKEUP)
/* SMWP */
	case HX_REPORT_SMWP_EVENT:
		length = (GEST_PTLG_ID_LEN + GEST_PTLG_HDR_LEN);
		break;
#endif
	default:
		I("Neither Normal Nor SMWP error!");
		ret_val = HX_PATH_FAIL;
		goto END_FUNCTION;
	}

	for (i = 0; i < length; i++) {
		check_sum_cal += buf[i];
		if (buf[i] == 0x00)
			zero_cnt++;
	}

	if (check_sum_cal % 0x100 != 0 && (ts_path != HX_REPORT_COORD) &&
		(ts_path != HX_REPORT_COORD_RAWDATA)) {
		I("point data_checksum not match check_sum_cal: 0x%02X",
			check_sum_cal);
		ret_val = HX_CHKSUM_FAIL;
	} else if (zero_cnt == length) {
		if (ts->use_irq)
			I("[HIMAX TP MSG] All Zero event");

		ret_val = HX_CHKSUM_FAIL;
	} else {
		if ((ts_path == HX_REPORT_COORD) ||
			(ts_path == HX_REPORT_COORD_RAWDATA)) {
			ret_val = HX_REPORT_DATA;
			goto END_FUNCTION;
		}
		/*Need to clear event stack here*/
		g_core_fp.fp_read_event_stack(buf,
			(HX_STACK_ORG_LEN -	g_hx_touch_data->touch_info_size));
	}

END_FUNCTION:
	return ret_val;
}

#if defined(HX_EXCP_RECOVERY)
static void himax_excp_hw_reset(void)
{
#if defined(HX_ZERO_FLASH)
	int result = 0;
#endif
	I("START EXCEPTION Reset");
	hx_hid_remove(g_himax_ts);
#if defined(HX_ZERO_FLASH)
	result = g_core_fp.fp_0f_op_file_dirly(g_fw_boot_upgrade_name);
	if (result)
		E("update FW fail, code[%d]!!", result);
	else {
		I("update FW success!!");
		hx_hid_probe(g_himax_ts);
	}
#else
	g_core_fp.fp_excp_ic_reset();
	hx_hid_probe(g_himax_ts);
#endif
	if (g_himax_ts->diag_cmd != 0)
		g_core_fp.fp_diag_register_set(g_himax_ts->diag_cmd,
			g_himax_ts->diag_storage_type,
			g_himax_ts->diag_dirly);
	I("END EXCEPTION Reset");
}
#endif

#if defined(HX_EXCP_RECOVERY)
#if defined(HW_ED_EXCP_EVENT)
static int himax_ts_event_check(struct himax_ts_data *ts,
		const uint8_t *buf, int ts_path, int ts_status)
{
	uint32_t hx_EB_event = 0;
	uint32_t hx_EC_event = 0;
	uint32_t hx_EE_event = 0;
	uint32_t hx_ED_event = 0;
	uint32_t hx_excp_event = 0;
	int shaking_ret = 0;

	uint32_t i = 0;
	uint32_t length = 0;
	int ret_val = ts_status;

	// if (g_ts_dbg != 0)
	// I("Entering, ts_status=%d!", ts_status);

	/* Normal */
	switch (ts_path) {
	case HX_REPORT_COORD:
		length = g_hx_touch_data->touch_info_size;
		break;
#if defined(HX_SMART_WAKEUP)
	/* SMWP */
	case HX_REPORT_SMWP_EVENT:
		length = (GEST_PTLG_ID_LEN + GEST_PTLG_HDR_LEN);
		break;
#endif
	case HX_REPORT_COORD_RAWDATA:
		length = g_hx_touch_data->touch_info_size;
		break;
	default:
		I("Neither Normal Nor SMWP error!");
		ret_val = HX_PATH_FAIL;
		goto END_FUNCTION;
	}

	// if (g_ts_dbg != 0)
	// I("Now Path=%d, Now status=%d, length=%d",
	//		ts_path, ts_status, length);

	if (ts_path == HX_REPORT_COORD || ts_path == HX_REPORT_COORD_RAWDATA) {
		for (i = 0; i < length; i++) {
			/* case 1 EXCEEPTION recovery flow */
			if (buf[i] == 0xEB) {
				hx_EB_event++;
			} else if (buf[i] == 0xEC) {
				hx_EC_event++;
			} else if (buf[i] == 0xEE) {
				hx_EE_event++;
			/* case 2 EXCEPTION recovery flow-Disable */
			} else if (buf[i] == 0xED) {
				hx_ED_event++;
			} else {
				g_zero_event_count = 0;
				break;
			}
		}
	}

	if (hx_EB_event == length) {
		hx_excp_event = length;
		hx_EB_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEB.");
	} else if (hx_EC_event == length) {
		hx_excp_event = length;
		hx_EC_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEC.");
	} else if (hx_EE_event == length) {
		hx_excp_event = length;
		hx_EE_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEE.");
	} else if (hx_ED_event == length) {
		g_core_fp.fp_0f_reload_to_active();
	}

	if ((hx_excp_event == length || hx_ED_event == length)
		&& (HX_HW_RESET_ACTIVATE == 0)
		&& (HX_EXCP_RESET_ACTIVATE == 0)
		&& (g_hx_touch_data->diag_cmd == 0)) {
		shaking_ret = g_core_fp.fp_ic_excp_recovery(
			hx_excp_event, hx_ED_event, length);

		if (shaking_ret == HX_EXCP_EVENT) {
			g_core_fp.fp_read_FW_status();
			himax_excp_hw_reset();
			ret_val = HX_EXCP_EVENT;
		} else if (shaking_ret == HX_ZERO_EVENT_COUNT) {
			g_core_fp.fp_read_FW_status();
			ret_val = HX_ZERO_EVENT_COUNT;
		} else {
			I("IC is running. Nothing to be done!");
			ret_val = HX_IC_RUNNING;
		}

	/* drop 1st interrupts after chip reset */
	} else if (HX_EXCP_RESET_ACTIVATE) {
		HX_EXCP_RESET_ACTIVATE = 0;
		I("Skip by HX_EXCP_RESET_ACTIVATE.");
		ret_val = HX_EXCP_REC_OK;
	}

END_FUNCTION:
	if (g_ts_dbg != 0)
		I("END, ret_val=%d!", ret_val);

	return ret_val;
}

#else
static int himax_ts_event_check(struct himax_ts_data *ts,
		const uint8_t *buf, int ts_path)
{
	uint32_t hx_EB_event = 0;
	uint32_t hx_EC_event = 0;
	uint32_t hx_ED_event = 0;
	uint32_t hx_excp_event = 0;
	uint32_t hx_zero_event = 0;
	int shaking_ret = 0;

	uint32_t i = 0;
	uint32_t length = 0;
	int ret_val = 0;

	/* Normal */
	switch (ts_path) {
	case HX_REPORT_COORD:
		length = g_hx_touch_data->touch_info_size;
		break;
#if defined(HX_SMART_WAKEUP)
/* SMWP */
	case HX_REPORT_SMWP_EVENT:
		length = (GEST_PTLG_ID_LEN + GEST_PTLG_HDR_LEN);
		break;
#endif
	case HX_REPORT_COORD_RAWDATA:
		length = g_hx_touch_data->touch_info_size;
		break;
	default:
		I("Neither Normal Nor SMWP error!");
		ret_val = HX_PATH_FAIL;
		goto END_FUNCTION;
	}

	if (ts_path == HX_REPORT_COORD || ts_path == HX_REPORT_COORD_RAWDATA) {
		for (i = 0; i < length; i++) {
			/* case 1 EXCEEPTION recovery flow */
			if (buf[i] == 0xEB) {
				hx_EB_event++;
			} else if (buf[i] == 0xEC) {
				hx_EC_event++;
			} else if (buf[i] == 0xED) {
				hx_ED_event++;

			/* case 2 EXCEPTION recovery flow-Disable */
			} else if (buf[i] == 0x00) {
				hx_zero_event++;
			} else {
				g_zero_event_count = 0;
				break;
			}
		}
	}

	if (hx_EB_event == length) {
		hx_excp_event = length;
		hx_EB_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEB.");
	} else if (hx_EC_event == length) {
		hx_excp_event = length;
		hx_EC_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEC.");
	} else if (hx_ED_event == length) {
		hx_excp_event = length;
		hx_ED_event_flag++;
		I("[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xED.");
	}
/*#if defined(HX_ZERO_FLASH)
 *	//This is for previous version(a, b) because HW pull TSIX
 *		low continuely after watchdog timeout reset
 *	else if (hx_zero_event == length) {
 *		//check zero flash status
 *		if (g_core_fp.fp_0f_esd_check() < 0) {
 *			g_zero_event_count = 6;
 *			I("[HIMAX TP MSG]: ESD event checked
				- ALL Zero in ZF.");
 *		} else {
 *			I("[HIMAX TP MSG]: Status check pass in ZF.");
 *		}
 *	}
 *#endif
 */

	if ((hx_excp_event == length || hx_zero_event == length)
		&& (HX_HW_RESET_ACTIVATE == 0)
		&& (HX_EXCP_RESET_ACTIVATE == 0)) {
		shaking_ret = g_core_fp.fp_ic_excp_recovery(
			hx_excp_event, hx_zero_event, length);

		if (shaking_ret == HX_EXCP_EVENT) {
			g_core_fp.fp_read_FW_status();
			himax_excp_hw_reset();
			ret_val = HX_EXCP_EVENT;
		} else if (shaking_ret == HX_ZERO_EVENT_COUNT) {
			g_core_fp.fp_read_FW_status();
			ret_val = HX_ZERO_EVENT_COUNT;
		} else {
			I("IC is running. Nothing to be done!");
			ret_val = HX_IC_RUNNING;
		}

	/* drop 1st interrupts after chip reset */
	} else if (HX_EXCP_RESET_ACTIVATE) {
		HX_EXCP_RESET_ACTIVATE = 0;
		I("Skip by HX_EXCP_RESET_ACTIVATE.");
		ret_val = HX_EXCP_REC_OK;
	}

END_FUNCTION:

	return ret_val;
}
#endif
#endif

static int himax_err_ctrl(struct himax_ts_data *ts,
		uint8_t *buf, int ts_path)
{
	int ts_status = HX_CHKSUM_FAIL;

#if defined(HX_RST_PIN_FUNC)
	if (HX_HW_RESET_ACTIVATE) {
		/* drop 1st interrupts after chip reset */
		HX_HW_RESET_ACTIVATE = 0;
		I("[HX_HW_RESET_ACTIVATE]Back from reset,ready to serve.");
		ts_status = HX_RST_OK;
		goto END_FUNCTION;
	}
#endif

	ts_status = himax_checksum_cal(ts, buf, ts_path);
	if (ts_status == HX_CHKSUM_FAIL) {
		goto CHK_FAIL;
	} else {
#if defined(HX_EXCP_RECOVERY)
		/* continuous N times record, not total N times. */
		g_zero_event_count = 0;
#endif
		goto END_FUNCTION;
	}

CHK_FAIL:
#if defined(HX_EXCP_RECOVERY)
	ts_status = himax_ts_event_check(ts, buf, ts_path);
#endif

END_FUNCTION:
	return ts_status;
}
/* end error_control*/

#if defined(WGP_SUPPORT)
/* start wgp_pen_id_crc */
static bool wgp_pen_id_crc(uint8_t *p_id)
{
	uint64_t pen_id, input;
	uint8_t hash_id, devidend;
	uint8_t pol = 0x43;
	int i = 0;

	// if (g_ts_dbg != 0) {
	// for (i = 0; i < 8; i++)
	//		I("pen id[%d]= %x",
	//			i, p_id[i]);
	// }
	pen_id = (uint64_t)p_id[0] | ((uint64_t)p_id[1] << 8) |
		((uint64_t)p_id[2] << 16) | ((uint64_t)p_id[3] << 24) |
		((uint64_t)p_id[4] << 32) | ((uint64_t)p_id[5] << 40) |
		((uint64_t)p_id[6] << 48);
	hash_id = p_id[7];
	// if (g_ts_dbg != 0)
	// I("pen id=%llx, hash id=%x",
	//		pen_id, hash_id);

	input = pen_id << 6;
	devidend = input >> (44 + 6);

	for (i = (44 + 6 - 1); i >= 0; i--)	{
		if (READ_VAR_BIT(devidend, 6))
			devidend = devidend ^ pol;
		devidend = devidend << 1 | READ_VAR_BIT(input, i);
	}
	if (READ_VAR_BIT(devidend, 6))
		devidend = devidend ^ pol;
	// if (g_ts_dbg != 0)
	// I("devidend=%x", devidend);

	if (devidend == hash_id) {
		// g_target_report_data->s[0].id = pen_id;
		return 1;
	}

	// g_target_report_data->s[0].id = 0;
	return 0;
}
#endif

#if defined(HX_HEATMAP_EN)
static void heatmap_decompress_12BITS(uint8_t *in_buf, uint8_t *target)
{
	int i = 0, in_offset = 0;
	uint8_t *in_ptr = NULL;
	uint16_t *target_ptr = NULL;
	// char *debug_buf = NULL;

	target[0] = in_buf[0];
	memcpy(&target[1], &in_buf[1], HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ);
	for (i = 0, in_offset = HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1;
		i < g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM; i += 2) {
		in_ptr = &in_buf[in_offset + i * 3 / 2];
		target_ptr = (uint16_t *)&target[HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1 + i * 2];
		*target_ptr = (uint16_t)in_ptr[0] | ((uint16_t)(in_ptr[2] & 0xF0) << 4);
		*(target_ptr + 1) = (uint16_t)(in_ptr[2] & 0x0F) << 8 | (uint16_t)in_ptr[1];
	}

	/* debug_buf = kzalloc((HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1 + g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM * 2) * 5, GFP_KERNEL);
	 * for (i = 0, in_offset = 0; i < (HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1 + g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM * 2); i++) {
	 *	if (i < HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1) {
	 *		if (i == 0)
	 *			in_offset += sprintf(debug_buf + in_offset, "Size:%d\n", (HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1 + g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM * 2));
	 *		in_offset += sprintf(debug_buf + in_offset, "%02X, ", target[i]);
	 *	} else if (i == HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1)
	 *		in_offset += sprintf(debug_buf + in_offset, "\n");
	 *	else {
	 *		if ((i - HEAT_MAP_INFO_SZ - HEAT_MAP_DATA_HDR_SZ - 1) % 2 == 1)
	 *			in_offset += sprintf(debug_buf + in_offset, "%04X, ", (uint16_t)target[i - 1] | ((uint16_t)target[i] << 8));
	 *
	 *		if (((i - HEAT_MAP_INFO_SZ - HEAT_MAP_DATA_HDR_SZ - 1) % 16 == 0) && (i - HEAT_MAP_INFO_SZ - HEAT_MAP_DATA_HDR_SZ - 1) > 0)
	 *			in_offset += sprintf(debug_buf + in_offset, "\n");
	 *	}
	 * }
	 * I("%s", debug_buf);
	 * kfree(debug_buf);
	 */
}
#endif

static int himax_ts_operation(struct himax_ts_data *ts,
		int ts_path)
{
	int ts_status = HX_TS_NORMAL_END;
	int ret = 0;
	uint32_t offset = 0;

	memset(ts->xfer_buff,
		0x00,
		g_hx_touch_data->touch_all_size * sizeof(uint8_t));
	ts_status = himax_touch_get(ts, ts->xfer_buff, ts_path);
	if (ts_status == HX_TS_GET_DATA_FAIL)
		goto END_FUNCTION;

	ts_status = himax_err_ctrl(ts, ts->xfer_buff, ts_path);
	if (!(ts_status == HX_REPORT_DATA || ts_status == HX_TS_NORMAL_END))
		goto END_FUNCTION;
	if ((ts_path != HX_REPORT_SMWP_EVENT) &&
		(g_himax_ts->hid_probe == true)) {
		offset = 0;
		if (ts->hid_req_cfg.input_RD_de == false) {
			ret = hx_hid_report(ts, ts->xfer_buff + offset + HID_REPORT_HDR_SZ,
				ts->hid_desc.max_input_length - HID_REPORT_HDR_SZ);
		}
		offset += ts->hid_desc.max_input_length;
		if (g_hx_ic_data->HX_STYLUS_FUNC) {
			if (ts->hid_req_cfg.input_RD_de == false) {
				ret += hx_hid_report(ts,
					ts->xfer_buff + offset + HID_REPORT_HDR_SZ,
					ts->hid_desc.max_input_length - HID_REPORT_HDR_SZ);
			}
			offset += ts->hid_desc.max_input_length;
		}
		#if defined(HX_HEATMAP_EN)
		#if defined(HX_HEATMAP_ENC_12BITS)
		heatmap_decompress_12BITS(ts->xfer_buff + offset + HID_REPORT_HDR_SZ,
			g_hx_touch_data->hx_heatmap_buf);
		ret += hx_hid_report(ts,
			g_hx_touch_data->hx_heatmap_buf,
			(g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM) * 2 +
			HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1);
		#endif
		#endif
	}
#if defined(HX_SMART_WAKEUP)
	else {
		ret = himax_wake_event_parse(ts);
		himax_wake_event_report();
	}
#endif

	if (ret != 0)
		ts_status = HX_TS_GET_DATA_FAIL;

END_FUNCTION:
	return ts_status;
}

#if defined(HX_SW_PWR_DETECT)
void himax_cable_detect_func(bool force_renew)
{
	struct himax_ts_data *ts = g_himax_ts;

	/*u32 connect_status = 0;*/
	uint8_t connect_status = 0;

	connect_status = g_himax_ts->latest_power_status;

	/* I("Touch: cable status=%d, cable_config=%p, usb_connected=%d\n",*/
	/*		connect_status, ts->cable_config, ts->usb_connected); */
	if (ts->cable_config) {
		if ((connect_status != ts->usb_connected) || force_renew) {
			if (connect_status) {
				ts->cable_config[1] = 0x01;
				ts->usb_connected = 0x01;
			} else {
				ts->cable_config[1] = 0x00;
				ts->usb_connected = 0x00;
			}

			g_core_fp.fp_usb_detect_set(ts->cable_config);
			I("Cable status change: 0x%2.2X",
					ts->usb_connected);
		}

		/*else*/
		/*	I("%s: Cable status is the same as*/
		/*		previous one, ignore.\n", __func__);*/
	}
}
#endif

void himax_ts_work(struct himax_ts_data *ts)
{

	int ts_status = HX_TS_NORMAL_END;
	int ts_path = 0;

	if (ts->notouch_frame > 0) {
		ts->notouch_frame--;
		return;
	}

#if defined(HX_SW_PWR_DETECT)
	himax_cable_detect_func(false);
#endif

	ts_path = himax_ts_work_status(ts);
	switch (ts_path) {
	case HX_REPORT_SMWP_EVENT:
		ts_status = himax_ts_operation(ts, ts_path);
		break;
	case HX_REPORT_COORD_RAWDATA:
		ts_status = himax_ts_operation(ts, ts_path);
		break;
	default:
		E("Path Fault! value=%d", ts_path);
	}

	if (ts_status == HX_TS_GET_DATA_FAIL) {
		I("Now reset the Touch chip.");
#if defined(HX_RST_PIN_FUNC)
		g_core_fp.fp_ic_reset(false, true);
#else
		g_core_fp.fp_system_reset();
#endif
#if defined(HX_ZERO_FLASH)
		if (g_core_fp.fp_0f_reload_to_active)
			g_core_fp.fp_0f_reload_to_active();
#endif
	}
}
/*end ts_work*/
enum hrtimer_restart himax_ts_timer_func(struct hrtimer *timer)
{
	struct himax_ts_data *ts;

	ts = container_of(timer, struct himax_ts_data, timer);
	queue_work(ts->himax_wq, &ts->work);
	hrtimer_start(&ts->timer, ktime_set(0, 12500000), HRTIMER_MODE_REL);

	return HRTIMER_NORESTART;
}

#if !defined(HX_ZERO_FLASH)
static int hx_chk_flash_sts(uint32_t size)
{
	int rslt = 0;

	I("Entering, %d", size);

	rslt = (!g_core_fp.fp_calculateChecksum(false, size));
	/*avoid the FW is full of zero*/
	rslt |= g_core_fp.fp_flash_lastdata_check(size);

	return rslt;
}
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
static int i_get_FW(void)
{
	int ret = -1;
	int result = NO_ERR;

	// mutex_lock(&g_himax_ts->hid_ioctl_lock);

	if (g_himax_ts->hid_req_cfg.fw != NULL) {
		hxfw = g_himax_ts->hid_req_cfg.fw;
		I("get fw from hid_req_cfg");
		result = NO_ERR;
		goto OUT;
	}

	ret = request_firmware(&hxfw, g_fw_boot_upgrade_name, g_himax_ts->dev);
	I("request file %s finished", g_fw_boot_upgrade_name);
	if (ret < 0) {
		E("%d: error code = %d", __LINE__, ret);
		result = OPEN_FILE_FAIL;
	}

OUT:
	// mutex_unlock(&g_himax_ts->hid_ioctl_lock);
	return result;
}

static int i_update_FW(void)
{
	int upgrade_times = 0;
	int8_t ret = 0;
	int8_t result = 0;

update_retry:
#if defined(HX_ZERO_FLASH)

	ret = g_core_fp.fp_firmware_update_0f(hxfw, 0);
	if (ret != 0) {
		upgrade_times++;
		E("TP upgrade error, upgrade_times = %d",
				upgrade_times);

		if (upgrade_times < 3)
			goto update_retry;
		else
			result = -1;

	} else {
		result = 1;/*upgrade success*/
		I("TP upgrade OK");
	}

#else

	if (hxfw->size == FW_SIZE_32k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_32k(
			(unsigned char *)hxfw->data, hxfw->size, false);
	else if (hxfw->size == FW_SIZE_60k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_60k(
			(unsigned char *)hxfw->data, hxfw->size, false);
	else if (hxfw->size == FW_SIZE_64k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_64k(
			(unsigned char *)hxfw->data, hxfw->size, false);
	else if (hxfw->size == FW_SIZE_124k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_124k(
			(unsigned char *)hxfw->data, hxfw->size, false);
	else if (hxfw->size == FW_SIZE_128k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_128k(
			(unsigned char *)hxfw->data, hxfw->size, false);
	else if (hxfw->size == FW_SIZE_255k)
		ret = g_core_fp.fp_fts_ctpm_fw_upgrade_with_sys_fs_255k(
			(unsigned char *)hxfw->data, hxfw->size, false);

	if (ret == 0) {
		upgrade_times++;
		E("TP upgrade error, upgrade_times = %d",
				upgrade_times);

		if (upgrade_times < 3)
			goto update_retry;
		else
			result = -1;

	} else {
		result = 1;/*upgrade success*/
		I("TP upgrade OK");
	}
#endif

	return result;
}
#endif

static int hx_hid_rd_init(void)
{
	int ret = 0;
	struct himax_ts_data *ts = g_himax_ts;
	const uint32_t x_num = g_hx_ic_data->HX_RX_NUM;
	const uint32_t y_num = g_hx_ic_data->HX_TX_NUM;
	unsigned int raw_data_sz = (x_num * y_num + x_num + y_num) * 2 + 4;
	uint32_t rd_sz = 0;

#if defined(HX_HID_DEBUG)
	if (ts->hid_req_cfg.input_RD_de == 0)
		rd_sz = ts->hid_desc.report_desc_length + host_ext_report_desc_sz;
	else
		rd_sz = host_heatmap_report_desc_sz + host_ext_report_desc_sz;
#else
	if (ts->hid_req_cfg.input_RD_de == 0)
		rd_sz = ts->hid_desc.report_desc_length;
	else
		rd_sz = host_heatmap_report_desc_sz;
#endif
	if (FLASH_VER_GET_VAL(addr_hid_rd_desc) != 0) {
		if (ts->hid_rd_data.rd_data != NULL &&
			(rd_sz != ts->hid_rd_data.rd_length)) {
			kfree(ts->hid_rd_data.rd_data);
			ts->hid_rd_data.rd_data = NULL;
		}

		if (ts->hid_rd_data.rd_data == NULL) {
			ts->hid_rd_data.rd_data = kzalloc(
				rd_sz, GFP_KERNEL);
		}

		if (ts->hid_rd_data.rd_data != NULL) {
			if (ts->hid_req_cfg.input_RD_de == 0) {
				memcpy((void *)ts->hid_rd_data.rd_data,
					&hxfw->data[FLASH_VER_GET_VAL(addr_hid_rd_desc)],
					ts->hid_desc.report_desc_length);
				ts->hid_rd_data.rd_length = ts->hid_desc.report_desc_length;
			} else {
				memcpy((void *)ts->hid_rd_data.rd_data,
					g_heatmap_rd.host_report_descriptor,
					host_heatmap_report_desc_sz);
				ts->hid_rd_data.rd_length = host_heatmap_report_desc_sz;
			}
#if defined(HX_HID_INSPECT) || defined(HX_HID_DEBUG)
			I("Re-assign HID DIAG size: original = %d, new = %d",
				le16_to_cpu(g_host_ext_rd.rd_struct.monitor.report_cnt),
				raw_data_sz);
			g_host_ext_rd.rd_struct.monitor.report_cnt = cpu_to_le16(raw_data_sz);
			memcpy((void *)(ts->hid_rd_data.rd_data + ts->hid_rd_data.rd_length),
				&(g_host_ext_rd.host_report_descriptor), host_ext_report_desc_sz);
			ts->hid_rd_data.rd_length += host_ext_report_desc_sz;
#endif
		} else {
			E("hid rd data alloc fail");
			ret = -ENOMEM;
		}
	}

	return ret;
}

static void hx_hid_register(void)
{
	if (g_himax_ts->hid_probe == true) {
		hid_destroy_device(g_himax_ts->hid);
		g_himax_ts->hid = NULL;
		g_himax_ts->hid_probe = false;
	}

	if (hx_hid_probe(g_himax_ts) != 0) {
		E("hid probe fail");
		g_himax_ts->hid_probe = false;
	} else {
		I("hid probe success");
		g_himax_ts->hid_probe = true;
	}
}

static int hx_hid_report_data_init(void)
{
	int ret = 0;
	struct himax_ts_data *ts = g_himax_ts;

	g_hx_touch_data->touch_info_size = ts->hid_desc.max_input_length;
	I("base touch_info_size = %d", g_hx_touch_data->touch_info_size);
	if (g_hx_ic_data->HX_STYLUS_FUNC) {
		g_hx_touch_data->touch_info_size += ts->hid_desc.max_input_length;
		I("include stylus touch_info_size = %d", g_hx_touch_data->touch_info_size);
	}
#if defined(HX_HEATMAP_EN)
	#if defined(HX_HEATMAP_ENC_12BITS)
	g_hx_touch_data->touch_info_size += HEAT_MAP_HEADER_SZ;
	g_hx_touch_data->touch_info_size += HEAT_MAP_INFO_SZ;
	g_hx_touch_data->touch_info_size += HEAT_MAP_DATA_HDR_SZ;
	g_hx_touch_data->heatmap_data_size = (g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM * 3) / 2;
	g_hx_touch_data->touch_info_size += g_hx_touch_data->heatmap_data_size;
	I("include heatmap touch_info_size = %d", g_hx_touch_data->touch_info_size);
	#endif
#endif
	g_hx_touch_data->touch_all_size = g_hx_touch_data->touch_info_size;

	if (himax_report_data_init() != 0) {
		E("report data init fail");
		ret = -ENOMEM;
	}

	return ret;
}

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
static void himax_boot_upgrade(struct work_struct *work)
{
	struct himax_ts_data *ts = g_himax_ts;
	// struct himax_platform_data *pdata = g_himax_ts->pdata;
#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
	int fw_sts = -1;
#endif
	bool upgrade_result = false;

	I("Entering");
	ic_boot_done = false;
#if defined(HX_ZERO_FLASH)
	g_boot_upgrade_flag = true;
#else
	if (hx_chk_flash_sts(g_hx_ic_data->flash_size) == 1) {
		E("check flash fail, please upgrade FW");
	#if defined(HX_BOOT_UPGRADE)
		g_boot_upgrade_flag = true;
	#else
		goto END;
	#endif
	} else {
		g_core_fp.fp_reload_disable(0);
		g_core_fp.fp_power_on_init();
		g_core_fp.fp_read_FW_ver();
		g_core_fp.fp_tp_info_check();
	}
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
	fw_sts = i_get_FW();
	if (fw_sts < NO_ERR)
		goto err_get_fw_failed;

	g_core_fp.fp_bin_desc_get((unsigned char *)hxfw->data, HX1K);

#if defined(HX_BOOT_UPGRADE)
	if (g_boot_upgrade_flag == false) {
		if (himax_auto_update_check() == 0)
			g_boot_upgrade_flag = true;
	}
#endif

	if (g_boot_upgrade_flag == true) {
		if (i_update_FW() <= 0) {
			E("Update FW fail");
			goto err_update_fw_failed;
		} else {
			I("Update FW success");
			if (!g_has_alg_overlay) {
				g_core_fp.fp_reload_disable(0);
				g_core_fp.fp_power_on_init();
			}
			// preload hid descriptors
			if (FLASH_VER_GET_VAL(addr_hid_desc) != 0) {
				memcpy(&(ts->hid_desc),
					&hxfw->data[FLASH_VER_GET_VAL(addr_hid_desc)],
					sizeof(struct hx_hid_desc_t));
				ts->hid_desc.desc_length = le16_to_cpu(ts->hid_desc.desc_length);
				ts->hid_desc.bcd_version = le16_to_cpu(ts->hid_desc.bcd_version);
				ts->hid_desc.report_desc_length = le16_to_cpu(ts->hid_desc.report_desc_length);
				ts->hid_desc.max_input_length = le16_to_cpu(ts->hid_desc.max_input_length);
				ts->hid_desc.max_output_length = le16_to_cpu(ts->hid_desc.max_output_length);
				ts->hid_desc.max_fragment_length = le16_to_cpu(ts->hid_desc.max_fragment_length);
				ts->hid_desc.vendor_id = le16_to_cpu(ts->hid_desc.vendor_id);
				ts->hid_desc.product_id = le16_to_cpu(ts->hid_desc.product_id);
				ts->hid_desc.version_id = le16_to_cpu(ts->hid_desc.version_id);
				ts->hid_desc.flags = le16_to_cpu(ts->hid_desc.flags);
			}
			g_core_fp.fp_tp_info_check();
			g_core_fp.fp_read_FW_ver();
			if (ts->pdata->pid != 0) {
				if (ts->pdata->pid != ts->hid_desc.product_id) {
					E("pid mismatch, pdata->pid = 0x%x, hid_desc.product_id = 0x%x",
						ts->pdata->pid, ts->hid_desc.product_id);
					goto err_pid_match_failed;
				} else {
					I("pid match, pdata->pid = 0x%x, hid_desc.product_id = 0x%x",
						ts->pdata->pid, ts->hid_desc.product_id);
				}
			}
			if (hx_hid_rd_init() != 0) {
				E("hid rd init fail");
				goto err_hid_rd_init_failed;
			} else {
				I("hid RD init success");
				upgrade_result = true;
			}
		}

		if (upgrade_result) {
			g_himax_ts->hid_req_cfg.handshake_get = FWUP_ERROR_BL_COMPLETE;
			mutex_unlock(&g_himax_ts->hid_ioctl_lock);
			usleep_range(1000 * 1000, 1000 * 1000);
			hx_hid_register();
			if (g_himax_ts->hid_probe == false) {
				goto err_hid_probe_failed;
			} else {
				if (hx_hid_report_data_init() != 0) {
					E("report data init fail");
					goto err_report_data_init_failed;
				}
			}
		} else {
			g_himax_ts->hid_req_cfg.handshake_get = FWUP_ERROR_FLASH_PROGRAMMING;
			mutex_unlock(&g_himax_ts->hid_ioctl_lock);
		}
	} else {
		I("No need to upgrade FW");
		g_himax_ts->hid_req_cfg.handshake_get = FWUP_ERROR_BL_COMPLETE;
		mutex_unlock(&g_himax_ts->hid_ioctl_lock);
	}

	if ((fw_sts == NO_ERR) && (g_himax_ts->hid_req_cfg.fw == NULL))
		release_firmware(hxfw);
	hxfw = NULL;
#endif
#if !defined(HX_ZERO_FLASH)
END:
#endif
	ic_boot_done = true;
	// ts->probe_finish = true;
	himax_int_enable(1);

	return;

err_report_data_init_failed:
	hx_hid_remove(g_himax_ts);
	g_himax_ts->hid_probe = false;
err_hid_probe_failed:
err_hid_rd_init_failed:
err_pid_match_failed:
err_update_fw_failed:
	if ((fw_sts == NO_ERR) && (g_himax_ts->hid_req_cfg.fw == NULL))
		release_firmware(hxfw);
	hxfw = NULL;
err_get_fw_failed:
	// ts->probe_finish = true;
	mutex_unlock(&g_himax_ts->hid_ioctl_lock);
}
#endif

void hx_hid_update(struct work_struct *work)
{
	struct himax_ts_data *ts = g_himax_ts;

	himax_int_enable(0);

	if (ts->hid_req_cfg.input_RD_de == 0) {
		himax_boot_upgrade(work);
	} else {
		if (hx_hid_rd_init() == 0) {
			I("hid rd init success");
			hx_hid_register();
			if (ts->hid_probe == true)
				hx_hid_report_data_init();
		}
		himax_int_enable(1);
	}
}

#if defined(HX_CONTAINER_SPEED_UP) || defined(HX_DELAYED_RESUME_RECOVERY)
static void himax_resume_work_func(struct work_struct *work)
{
	himax_chip_resume(g_himax_ts);
}
#endif

#if defined(HX_DELAYED_RESUME_RECOVERY)
DECLARE_DELAYED_WORK(himax_resume_delayed_work, himax_resume_work_func);
#endif

#if defined(HX_SMART_WAKEUP)
#if defined(HX_GESTURE_TRACK)
static void gest_pt_log_coordinate(int rx, int tx)
{
	/*driver report x y with range 0 - 255 , we scale it up to x/y pixel*/
	gest_pt_x[gest_pt_cnt] = rx * (ic_data->HX_X_RES) / 255;
	gest_pt_y[gest_pt_cnt] = tx * (ic_data->HX_Y_RES) / 255;
}
#endif
static int himax_wake_event_parse(struct himax_ts_data *ts)
{
	uint8_t *buf = wake_event_buffer;
#if defined(HX_GESTURE_TRACK)
	int tmp_max_x = 0x00;
	int tmp_min_x = 0xFFFF;
	int tmp_max_y = 0x00;
	int tmp_min_y = 0xFFFF;
	int gest_len;
#endif
	int i = 0, check_FC = 0, ret;
	int j = 0, gesture_pos = 0, gesture_flag = 0;

	// if (g_ts_dbg != 0)
		// I("Entering!, ts_status=%d", ts_status);

	if (buf == NULL) {
		ret = -ENOMEM;
		goto END;
	}

	memcpy(buf, hx_touch_data->hx_event_buf, hx_touch_data->event_size);

	for (i = 0; i < GEST_PTLG_ID_LEN; i++) {
		for (j = 0; j < GEST_SUP_NUM; j++) {
			if (buf[i] == gest_event[j]) {
				gesture_flag = buf[i];
				gesture_pos = j;
				break;
			}
		}
		I("0x%2.2X ", buf[i]);
		if (buf[i] == gesture_flag) {
			check_FC++;
		} else {
			I("ID START at %x , value = 0x%2X skip the event",
					i, buf[i]);
			break;
		}
	}

	I("Himax gesture_flag= %x", gesture_flag);
	I("Himax check_FC is %d", check_FC);

	if (check_FC != GEST_PTLG_ID_LEN) {
		ret = 0;
		goto END;
	}

	if (buf[GEST_PTLG_ID_LEN] != GEST_PTLG_HDR_ID1
	|| buf[GEST_PTLG_ID_LEN + 1] != GEST_PTLG_HDR_ID2) {
		ret = 0;
		goto END;
	}

#if defined(HX_GESTURE_TRACK)

	if (buf[GEST_PTLG_ID_LEN] == GEST_PTLG_HDR_ID1
	&& buf[GEST_PTLG_ID_LEN + 1] == GEST_PTLG_HDR_ID2) {
		gest_len = buf[GEST_PTLG_ID_LEN + 2];
		I("gest_len = %d", gest_len);
		i = 0;
		gest_pt_cnt = 0;
		I("gest doornidate start");

		while (i < (gest_len + 1) / 2) {
			gest_pt_log_coordinate(
					buf[GEST_PTLG_ID_LEN + 4 + i * 2],
					buf[GEST_PTLG_ID_LEN + 4 + i * 2 + 1]);
			i++;
			I("gest_pt_x[%d]=%d,gest_pt_y[%d]=%d",
				gest_pt_cnt,
				gest_pt_x[gest_pt_cnt],
				gest_pt_cnt,
				gest_pt_y[gest_pt_cnt]);
			gest_pt_cnt += 1;
		}

		if (gest_pt_cnt) {
			for (i = 0; i < gest_pt_cnt; i++) {
				if (tmp_max_x < gest_pt_x[i])
					tmp_max_x = gest_pt_x[i];
				if (tmp_min_x > gest_pt_x[i])
					tmp_min_x = gest_pt_x[i];
				if (tmp_max_y < gest_pt_y[i])
					tmp_max_y = gest_pt_y[i];
				if (tmp_min_y > gest_pt_y[i])
					tmp_min_y = gest_pt_y[i];
			}

			I("gest_point x_min=%d,x_max=%d,y_min=%d,y_max=%d",
				tmp_min_x, tmp_max_x, tmp_min_y, tmp_max_y);

			gest_start_x = gest_pt_x[0];
			hx_gesture_coor[0] = gest_start_x;
			gest_start_y = gest_pt_y[0];
			hx_gesture_coor[1] = gest_start_y;
			gest_end_x = gest_pt_x[gest_pt_cnt - 1];
			hx_gesture_coor[2] = gest_end_x;
			gest_end_y = gest_pt_y[gest_pt_cnt - 1];
			hx_gesture_coor[3] = gest_end_y;
			gest_width = tmp_max_x - tmp_min_x;
			hx_gesture_coor[4] = gest_width;
			gest_height = tmp_max_y - tmp_min_y;
			hx_gesture_coor[5] = gest_height;
			gest_mid_x = (tmp_max_x + tmp_min_x) / 2;
			hx_gesture_coor[6] = gest_mid_x;
			gest_mid_y = (tmp_max_y + tmp_min_y) / 2;
			hx_gesture_coor[7] = gest_mid_y;
			/*gest_up_x*/
			hx_gesture_coor[8] = gest_mid_x;
			/*gest_up_y*/
			hx_gesture_coor[9] = gest_mid_y - gest_height / 2;
			/*gest_down_x*/
			hx_gesture_coor[10] = gest_mid_x;
			/*gest_down_y*/
			hx_gesture_coor[11] = gest_mid_y + gest_height / 2;
			/*gest_left_x*/
			hx_gesture_coor[12] = gest_mid_x - gest_width / 2;
			/*gest_left_y*/
			hx_gesture_coor[13] = gest_mid_y;
			/*gest_right_x*/
			hx_gesture_coor[14] = gest_mid_x + gest_width / 2;
			/*gest_right_y*/
			hx_gesture_coor[15] = gest_mid_y;
		}
	}

#endif

	if (!ts->gesture_cust_en[gesture_pos]) {
		I("NOT report key [%d] = %d",
				gesture_pos, gest_key_def[gesture_pos]);
		g_target_report_data->SMWP_event_chk = 0;
		ret = 0;
	} else {
		g_target_report_data->SMWP_event_chk =
				gest_key_def[gesture_pos];
		ret = gesture_pos;
	}
END:
	return ret;
}

static void himax_wake_event_report(void)
{
	int KEY_EVENT = g_target_report_data->SMWP_event_chk;

	if (g_ts_dbg != 0)
		I("Entering!");

	if (KEY_EVENT) {
		I("SMART WAKEUP KEY event %d press", KEY_EVENT);
		input_report_key(private_ts->input_dev, KEY_EVENT, 1);
		input_sync(private_ts->input_dev);
		I("SMART WAKEUP KEY event %d release",
				KEY_EVENT);
		input_report_key(private_ts->input_dev, KEY_EVENT, 0);
		input_sync(private_ts->input_dev);
#if defined(HX_GESTURE_TRACK)
		I("gest_start_x=%d,start_y=%d,end_x=%d,end_y=%d",
			gest_start_x,
			gest_start_y,
			gest_end_x,
			gest_end_y);
		I("gest_width=%d,height=%d,mid_x=%d,mid_y=%d",
			gest_width,
			gest_height,
			gest_mid_x,
			gest_mid_y);
		I("gest_up_x=%d,up_y=%d,down_x=%d,down_y=%d",
			hx_gesture_coor[8],
			hx_gesture_coor[9],
			hx_gesture_coor[10],
			hx_gesture_coor[11]);
		I("gest_left_x=%d,left_y=%d,right_x=%d,right_y=%d",
			hx_gesture_coor[12],
			hx_gesture_coor[13],
			hx_gesture_coor[14],
			hx_gesture_coor[15]);
#endif
		g_target_report_data->SMWP_event_chk = 0;
	}
}

#endif

int himax_report_data_init(void)
{
#if defined(HX_SMART_WAKEUP) || defined(HX_HEATMAP_EN)
	int ret = 0;
#endif

#if defined(HX_SMART_WAKEUP)
	wake_event_buffer = kcalloc(hx_touch_data->event_size,
			sizeof(uint8_t), GFP_KERNEL);
	if (wake_event_buffer == NULL) {
		ret = -ENOMEM;
		goto mem_alloc_fail_smwp;
	}

	hx_touch_data->hx_event_buf = kzalloc(sizeof(uint8_t)
			* (hx_touch_data->event_size), GFP_KERNEL);
	if (hx_touch_data->hx_event_buf == NULL) {
		ret = -ENOMEM;
		goto mem_alloc_fail_event_buf;
	}
#endif

	if (g_hx_touch_data->hx_rawdata_buf != NULL) {
		kfree(g_hx_touch_data->hx_rawdata_buf);
		g_hx_touch_data->hx_rawdata_buf = NULL;
	}

	g_hx_touch_data->hx_rawdata_buf = kzalloc(
		g_hx_touch_data->touch_info_size, GFP_KERNEL);
	if (g_hx_touch_data->hx_rawdata_buf == NULL) {
		E("g_hx_touch_data->hx_rawdata_buf kzalloc failed!");
		ret = -ENOMEM;
		goto fail_1;
	}
#if defined(HX_HEATMAP_EN)
	if (g_hx_touch_data->hx_heatmap_buf != NULL) {
		kfree(g_hx_touch_data->hx_heatmap_buf);
		g_hx_touch_data->hx_heatmap_buf = NULL;
	}

	g_hx_touch_data->hx_heatmap_buf = kzalloc(
		(g_hx_ic_data->HX_RX_NUM * g_hx_ic_data->HX_TX_NUM) * 2 +
		HEAT_MAP_INFO_SZ + HEAT_MAP_DATA_HDR_SZ + 1, GFP_KERNEL);
	if (g_hx_touch_data->hx_heatmap_buf == NULL) {
		E("g_hx_touch_data->hx_heatmap_buf kzalloc failed!");
		ret = -ENOMEM;
		goto fail_heatmap;
	}
#endif

	return 0;

#if defined(HX_HEATMAP_EN)
fail_heatmap:
#endif
// fail_2:
	kfree(g_hx_touch_data->hx_rawdata_buf);
	g_hx_touch_data->hx_rawdata_buf = NULL;

fail_1:
	// kfree(g_hx_touch_data);
	// g_hx_touch_data = NULL;

#if defined(HX_SMART_WAKEUP)
mem_alloc_fail_event_buf:
	kfree(wake_event_buffer);
	wake_event_buffer = NULL;
mem_alloc_fail_smwp:
#endif

	return ret;
}

void himax_report_data_deinit(void)
{
#if defined(HX_HEATMAP_EN)
	kfree(g_hx_touch_data->hx_heatmap_buf);
	g_hx_touch_data->hx_heatmap_buf = NULL;
#endif
	kfree(g_hx_touch_data->hx_rawdata_buf);
	g_hx_touch_data->hx_rawdata_buf = NULL;
#if defined(HX_SMART_WAKEUP)
	kfree(wake_event_buffer);
	wake_event_buffer = NULL;
	kfree(g_hx_touch_data->hx_event_buf);
	g_hx_touch_data->hx_event_buf = NULL;
#endif
}

int himax_chip_init(void)
{
	int err = PROBE_FAIL;
	struct himax_ts_data *ts = g_himax_ts;
#if defined(CONFIG_OF) || defined(HX_SW_PWR_DETECT)
	struct himax_platform_data *pdata = g_himax_ts->pdata;
#endif

	g_himax_ts->chip_max_dsram_size = 0;
	g_himax_ts->notouch_frame = 0;
	g_himax_ts->ic_notouch_frame = 0;

	if (g_core_fp.fp_chip_init != NULL) {
		g_core_fp.fp_chip_init();
	} else {
		E("function point of chip_init is NULL!");
		goto error_ic_init_failed;
	}
	g_core_fp.fp_touch_information();

	spin_lock_init(&ts->irq_lock);

	if (himax_ts_register_interrupt()) {
		E("register interrupt failed");
		goto err_register_interrupt_failed;
	}

	himax_int_enable(0);

#if defined(HX_ZERO_FLASH)
	g_update_cfg_buf = kzalloc(g_himax_ts->chip_max_dsram_size *
		sizeof(uint8_t), GFP_KERNEL);
		if (g_update_cfg_buf == NULL) {
			err = -ENOMEM;
			goto err_update_cfg_buf_adlled;
		}
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
	ts->himax_boot_upgrade_wq =
		create_singlethread_workqueue("HX_boot_upgrade");
	if (!ts->himax_boot_upgrade_wq) {
		E("allocate himax_boot_upgrade_wq failed");
		err = -ENOMEM;
		goto err_boot_upgrade_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->work_boot_upgrade, himax_boot_upgrade);
	queue_delayed_work(ts->himax_boot_upgrade_wq, &ts->work_boot_upgrade,
			msecs_to_jiffies(HX_DELAY_BOOT_UPDATE));
#endif

#if defined(HX_HID_DEBUG)
	ts->himax_hid_debug_wq =
		create_singlethread_workqueue("HX_hid_debug");
	if (!ts->himax_hid_debug_wq) {
		E("allocate himax_hid_debug_wq failed");
		err = -ENOMEM;
		goto err_hid_debug_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->work_self_test, hx_self_test);
	INIT_DELAYED_WORK(&ts->work_hid_update, hx_hid_update);
	// INIT_DELAYED_WORK(&ts->work_get_data, hx_get_data);
#endif

	g_core_fp.fp_calc_touch_data_size();

	/*Himax Power On and Load Config*/
/*	if (himax_loadSensorConfig(pdata)) {
 *		E("Load Sesnsor configuration failed, unload driver.");
 *		goto err_detect_failed;
 *	}
 */

#if defined(CONFIG_OF)
	pdata->cable_config[0]             = 0xF0;
	pdata->cable_config[1]             = 0x00;
#endif

	ts->suspended                      = false;

#if defined(HX_SW_PWR_DETECT)
	ts->usb_connected = 0x00;
	ts->cable_config = pdata->cable_config;
#endif

#if defined(HX_SMART_WAKEUP)
	ts->SMWP_enable = 0;
#if defined(KERNEL_VER_ABOVE_4_19)
	ts->ts_SMWP_wake_lock =
		wakeup_source_register(ts->dev, HIMAX_common_NAME);
#else
	if (!ts->ts_SMWP_wake_lock)
		ts->ts_SMWP_wake_lock = kzalloc(sizeof(struct wakeup_source),
			GFP_KERNEL);

	if (!ts->ts_SMWP_wake_lock) {
		E("allocate ts_SMWP_wake_lock failed");
		goto err_smwp_wake_lock_failed;
	}

	wakeup_source_init(ts->ts_SMWP_wake_lock, HIMAX_common_NAME);
#endif
#endif

#if defined(HX_CONTAINER_SPEED_UP)
	ts->ts_int_workqueue =
			create_singlethread_workqueue("himax_ts_resume_wq");
	if (!ts->ts_int_workqueue) {
		E("create ts_resume workqueue failed");
		goto err_create_ts_resume_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->ts_int_work, himax_resume_work_func);
#endif

	ts->initialized = true;
	return 0;

#if defined(HX_CONTAINER_SPEED_UP)
	cancel_delayed_work_sync(&ts->ts_int_work);
	destroy_workqueue(ts->ts_int_workqueue);
err_create_ts_resume_wq_failed:
#endif
#if defined(HX_SMART_WAKEUP)
#if defined(KERNEL_VER_ABOVE_4_19)
	wakeup_source_unregister(ts->ts_SMWP_wake_lock);
#else
	wakeup_source_trash(ts->ts_SMWP_wake_lock);
	kfree(ts->ts_SMWP_wake_lock);
	ts->ts_SMWP_wake_lock = NULL;
err_smwp_wake_lock_failed:
#endif
#endif
#if defined(HX_HID_DEBUG)
	// cancel_delayed_work_sync(&ts->work_get_data);
	cancel_delayed_work_sync(&ts->work_self_test);
	destroy_workqueue(ts->himax_hid_debug_wq);
err_hid_debug_wq_failed:
#endif
#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
	cancel_delayed_work_sync(&ts->work_boot_upgrade);
	destroy_workqueue(ts->himax_boot_upgrade_wq);
err_boot_upgrade_wq_failed:
#endif
#if defined(HX_ZERO_FLASH)
	kfree(g_update_cfg_buf);
err_update_cfg_buf_adlled:
#endif
	himax_ts_unregister_interrupt();
err_register_interrupt_failed:
error_ic_init_failed:
	probe_fail_flag = 1;
	return err;
}

void himax_chip_deinit(void)
{
	struct himax_ts_data *ts = g_himax_ts;

#if defined(HX_ZERO_FLASH)
	if (g_update_cfg_buf != NULL)
		kfree(g_update_cfg_buf);
#endif

	himax_ts_unregister_interrupt();

#if defined(CONFIG_TOUCHSCREEN_HIMAX_INSPECT)
	himax_inspect_data_clear();
#endif

	himax_report_data_deinit();

#if defined(HX_SMART_WAKEUP)
#if defined(KERNEL_VER_ABOVE_4_19)
	wakeup_source_unregister(ts->ts_SMWP_wake_lock);
#else
	wakeup_source_trash(ts->ts_SMWP_wake_lock);
	kfree(ts->ts_SMWP_wake_lock);
	ts->ts_SMWP_wake_lock = NULL;
#endif
#endif

#if defined(HX_CONTAINER_SPEED_UP)
	cancel_delayed_work_sync(&ts->ts_int_work);
	destroy_workqueue(ts->ts_int_workqueue);
#endif

#if defined(HX_HID_DEBUG)
	// cancel_delayed_work_sync(&ts->work_get_data);
	cancel_delayed_work_sync(&ts->work_self_test);
	destroy_workqueue(ts->himax_hid_debug_wq);
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
	cancel_delayed_work_sync(&ts->work_boot_upgrade);
	destroy_workqueue(ts->himax_boot_upgrade_wq);
#endif
	probe_fail_flag = 0;

	I("Common section deinited!");
}

static void himax_platform_deinit(void)
{
	struct himax_ts_data *ts = g_himax_ts;
	struct himax_platform_data *pdata = NULL;
#if !defined(CONFIG_OF)
	int ret = 0;
#endif

	I("entering");

	if (ts == NULL) {
		E("ts is NULL");
		return;
	}

	pdata = g_himax_ts->pdata;
	if (pdata == NULL) {
		E("pdata is NULL");
		return;
	}

#if !defined(CONFIG_OF)
	if (pdata->power) {
		ret = pdata->power(0);
		if (ret < 0)
			E("power on failed");
	}
#endif

	himax_gpio_power_deconfig(pdata);

	if (g_hx_touch_data != NULL) {
		kfree(g_hx_touch_data);
		g_hx_touch_data = NULL;
	}

	if (g_hx_ic_data != NULL) {
		kfree(g_hx_ic_data);
		g_hx_ic_data = NULL;
	}

	kfree(pdata);
	pdata = NULL;
	g_himax_ts->pdata = NULL;

	if (ts->xfer_buff != NULL) {
		devm_kfree(ts->dev, ts->xfer_buff);
		ts->xfer_buff = NULL;
	}

	I("exit");
}

static bool himax_platform_init(struct himax_platform_data *local_pdata)
{
	int err = PROBE_FAIL;
	struct himax_ts_data *ts = g_himax_ts;
	struct himax_platform_data *pdata;
#if !defined(CONFIG_OF)
	int ret = 0;
#endif

	I("entering");
	ts->xfer_buff = devm_kzalloc(ts->dev,
		HX_FULL_STACK_RAWDATA_SIZE * sizeof(uint8_t),
		GFP_KERNEL);
	if (ts->xfer_buff == NULL) {
		err = -ENOMEM;
		goto err_xfer_buff_fail;
	}

	I("PDATA START");
	pdata = kzalloc(sizeof(struct himax_platform_data), GFP_KERNEL);
	if (pdata == NULL) { /*Allocate Platform data space*/
		err = -ENOMEM;
		goto err_dt_platform_data_fail;
	}

	I("g_hx_ic_data START");
	g_hx_ic_data = kzalloc(sizeof(struct himax_ic_data), GFP_KERNEL);
	if (g_hx_ic_data == NULL) { /*Allocate IC data space*/
		err = -ENOMEM;
		goto err_dt_ic_data_fail;
	}
	memset(g_hx_ic_data, 0xFF, sizeof(struct himax_ic_data));
	/* default 128k, different size please follow HX83121A style */
	g_hx_ic_data->flash_size = 131072;

	/* allocate report data */
	g_hx_touch_data = kzalloc(sizeof(struct himax_report_data), GFP_KERNEL);
	if (g_hx_touch_data == NULL) {
		err = -ENOMEM;
		goto err_alloc_touch_data_failed;
	}

	memcpy(pdata, local_pdata, sizeof(struct himax_platform_data));
	ts->pdata = pdata;

#if defined(HX_RST_PIN_FUNC)
	ts->rst_gpio = pdata->gpio_reset;
#endif

	if (himax_gpio_power_config(pdata) < 0) {
		E("gpio config fail, exit!");
		goto err_power_config_failed;
	}

#if !defined(CONFIG_OF)
	if (pdata->power) {
		ret = pdata->power(1);
		if (ret < 0) {
			E("power on failed");
			goto err_power_failed;
		}
	}
#endif

#if defined(CONFIG_OF)
	ts->power = pdata->power;
#endif
	I("Completed.");

	return true;

#if !defined(CONFIG_OF)
err_power_failed:
#endif
	himax_gpio_power_deconfig(pdata);
err_power_config_failed:
	kfree(g_hx_touch_data);
	g_hx_touch_data = NULL;
err_alloc_touch_data_failed:
	kfree(g_hx_ic_data);
	g_hx_ic_data = NULL;
err_dt_ic_data_fail:
	kfree(pdata);
	pdata = NULL;
err_dt_platform_data_fail:
	devm_kfree(ts->dev, ts->xfer_buff);
	ts->xfer_buff = NULL;
err_xfer_buff_fail:
	return false;
}

int himax_spi_drv_probe(struct spi_device *spi)
{
	struct himax_ts_data *ts = NULL;
	int ret = 0;
	bool bret = false;
	static struct himax_platform_data pdata = {0};
#if !defined(__HIMAX_MOD__)
	struct time_var current_time;

	if (((g_deferred_start.tv_sec != 0) ||
			(g_deferred_start.tv_nsec != 0)) && g_ic_det_delay) {
		time_func(&current_time);
		if (time_diff(&g_deferred_start, &current_time) <
			g_ic_det_delay) {
			D("delay time not reach, defer probe");
			return -EPROBE_DEFER;
		}
		I("delay time reach, probe again!");
	}
#endif
	I("Enter");
	if (spi->master->flags & SPI_MASTER_HALF_DUPLEX) {
		E("Full duplex not supported by host");
		return -EIO;
	}

#if defined(CONFIG_OF)
	if (himax_parse_dt(spi->dev.of_node, &pdata) < 0) {
		I(" parse OF data failed!");
		return -ENODEV;
	}
#elif defined(CONFIG_ACPI)
	if (himax_parse_acpi(&(spi->dev), &pdata) < 0) {
		I(" parse acpi data failed!");
		return -ENODEV;
	}
#endif

#if !defined(__HIMAX_MOD__)
	if (pdata.ic_det_delay > 0) {
		if ((g_deferred_start.tv_sec == 0) &&
			(g_deferred_start.tv_nsec == 0)) {
			I("delay %d ms for IC detect",
				pdata.ic_det_delay);
			g_ic_det_delay = pdata.ic_det_delay;
			time_func(&g_deferred_start);
			return -EPROBE_DEFER;
		}
	}
#endif

	g_xfer_data = kzalloc(BUS_RW_MAX_LEN, GFP_KERNEL);
	if (g_xfer_data == NULL) {
		E("allocate g_xfer_data failed");
		ret = -ENOMEM;
		goto err_alloc_g_xfer_data_failed;
	}

	if (g_himax_ts == NULL) {
		ts = kzalloc(sizeof(struct himax_ts_data), GFP_KERNEL);
		if (ts == NULL) {
			E("allocate himax_ts_data failed");
			ret = -ENOMEM;
			goto err_alloc_data_failed;
		}
		g_himax_ts = ts;
	} else {
		ts = g_himax_ts;
	}

	spi->bits_per_word = 8;
	spi->mode = SPI_MODE_3;
	spi->chip_select = 0;

	ts->spi = spi;
	mutex_init(&ts->rw_lock);
	mutex_init(&ts->reg_lock);
	mutex_init(&ts->hid_ioctl_lock);
	ts->dev = &spi->dev;
	dev_set_drvdata(&spi->dev, ts);
	spi_set_drvdata(spi, ts);

	ts->probe_finish = false;
	ts->initialized = false;
	ic_boot_done = false;
	bret = himax_platform_init(&pdata);
	if (bret == false) {
		E("platform init failed");
		ret = -ENODEV;
		goto error_platform_init_failed;
	}

	bret = g_core_fp.fp_chip_detect();
	if (bret == false) {
		E("IC detect failed");
		ret = -ENODEV;
		goto error_ic_detect_failed;
	}

	ret = himax_chip_init();
	if (ret < 0)
		goto err_init_failed;

#if defined(CONFIG_FB)
	ts->himax_att_wq = create_singlethread_workqueue("HMX_ATT_request");
	if (!ts->himax_att_wq) {
		E(" allocate himax_att_wq failed");
		ret = -ENOMEM;
		goto err_get_intr_bit_failed;
	}

	INIT_DELAYED_WORK(&ts->work_att, himax_fb_register);
	queue_delayed_work(ts->himax_att_wq, &ts->work_att,
			msecs_to_jiffies(0));
#endif

#if defined(HX_SW_PWR_DETECT)
	ts->himax_pwr_wq = create_singlethread_workqueue("HMX_PWR_request");
	if (!ts->himax_pwr_wq) {
		E(" allocate himax_pwr_wq failed");
		ret = -ENOMEM;
		goto err_create_pwr_wq_failed;
	}

	INIT_DELAYED_WORK(&ts->work_pwr, himax_pwr_register);
	queue_delayed_work(ts->himax_pwr_wq, &ts->work_pwr,
			msecs_to_jiffies(0));
#endif

	ts->probe_finish = true;

	return ret;

#if defined(HX_SW_PWR_DETECT)
err_create_pwr_wq_failed:
#endif
#if defined(CONFIG_FB)
	cancel_delayed_work_sync(&ts->work_att);
	destroy_workqueue(ts->himax_att_wq);
err_get_intr_bit_failed:
#endif
	himax_chip_deinit();
err_init_failed:
error_ic_detect_failed:
	himax_platform_deinit();
error_platform_init_failed:
	kfree(ts);
	ts = NULL;
	g_himax_ts = NULL;
err_alloc_data_failed:
	kfree(g_xfer_data);
	g_xfer_data = NULL;
err_alloc_g_xfer_data_failed:

	return ret;
}

#if defined(KERNEL_VER_ABOVE_5_15)
static void himax_spi_drv_remove(struct spi_device *spi)
#else
static int himax_spi_drv_remove(struct spi_device *spi)
#endif
{
	struct himax_ts_data *ts = spi_get_drvdata(spi);

	if (ts->probe_finish) {
		if (ic_boot_done == true) {
			himax_int_enable(0);

			if (ts->hid_probe == true) {
				hx_hid_remove(ts);
				ts->hid_probe = false;
			}

			if (ts->hid_rd_data.rd_data != NULL) {
				kfree(ts->hid_rd_data.rd_data);
				ts->hid_rd_data.rd_data = NULL;
			}

			himax_report_data_deinit();

			ic_boot_done = false;
		}
	#if defined(HX_SW_PWR_DETECT)
		power_supply_unreg_notifier(&ts->power_notif);
		cancel_delayed_work_sync(&ts->work_pwr);
		destroy_workqueue(ts->himax_pwr_wq);
	#endif
	#if defined(CONFIG_FB)
		if (fb_unregister_client(&ts->fb_notif))
			E("Err occur while unregister fb_noti.");
		cancel_delayed_work_sync(&ts->work_att);
		destroy_workqueue(ts->himax_att_wq);
	#endif
	#if defined(HX_ZERO_FLASH)
		if (g_update_cfg_buf != NULL)
			kfree(g_update_cfg_buf);
	#endif

		himax_ts_unregister_interrupt();

	#if defined(CONFIG_TOUCHSCREEN_HIMAX_INSPECT)
		himax_inspect_data_clear();
	#endif

	#if defined(HX_CONTAINER_SPEED_UP)
		cancel_delayed_work_sync(&ts->ts_int_work);
		destroy_workqueue(ts->ts_int_workqueue);
	#endif

	#if defined(HX_HID_DEBUG)
		// cancel_delayed_work_sync(&ts->work_get_data);
		cancel_delayed_work_sync(&ts->work_self_test);
		destroy_workqueue(ts->himax_hid_debug_wq);
	#endif

	#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
		cancel_delayed_work_sync(&ts->work_boot_upgrade);
		destroy_workqueue(ts->himax_boot_upgrade_wq);
	#endif
		himax_platform_deinit();
		ts->pdata = NULL;
		kfree(ts);
		ts = NULL;
		probe_fail_flag = 0;
	}
	spi_set_drvdata(spi, NULL);
	kfree(g_xfer_data);

	I("completed.");
#if !defined(KERNEL_VER_ABOVE_5_15)
	return 0;
#endif
}

static void print_config(void)
{
#if defined(__HIMAX_MOD__)
	I("__HIMAX_MOD__ defined.");
#endif
#if defined(CONFIG_DRM_ROCKCHIP)
	I("CONFIG_DRM_ROCKCHIP defined.");
#endif
#if defined(CONFIG_FB)
	I("CONFIG_FB defined.");
#endif
#if defined(CONFIG_OF)
	I("CONFIG_OF defined.");
#endif
#if defined(CONFIG_ACPI)
	I("CONFIG_ACPI defined.");
#endif
#if defined(HX_SW_PWR_DETECT)
	I("HX_SW_PWR_DETECT defined.");
#endif
#if defined(HX_HID_INSPECT)
	I("HX_HID_INSPECT defined.");
#endif
#if defined(HX_HID_DEBUG)
	I("HX_HID_DEBUG defined.");
#endif
#if defined(HX_BOOT_UPGRADE)
	I("HX_BOOT_UPGRADE defined.");
#endif
#if defined(HX_ZERO_FLASH)
	I("HX_ZERO_FLASH defined.");
#endif
#if defined(HX_RST_PIN_FUNC)
	I("HX_RST_PIN_FUNC defined.");
#endif
#if defined(HW_ED_EXCP_EVENT)
	I("HW_ED_EXCP_EVENT defined.");
#endif
#if defined(HX_EXCP_RECOVERY)
	I("HX_EXCP_RECOVERY defined.");
#endif
#if defined(HX_OPT_HW_CRC)
	I("HX_OPT_HW_CRC defined.");
#endif
#if defined(WGP_SUPPORT)
	I("WGP_SUPPORT defined.");
#endif
#if defined(HX_BOOT_UPGRADE)
	I("HX_BOOT_UPGRADE defined.");
#endif
#if defined(HX_CODE_OVERLAY)
	I("HX_CODE_OVERLAY defined.");
#endif
#if defined(HX_HEATMAP_EN)
	I("HX_HEATMAP_EN defined.");
#endif
#if defined(HX_HEATMAP_ENC_12BITS)
	I("HX_HEATMAP_ENC_12BITS defined.");
#endif
#if defined(HX_CONTAINER_SPEED_UP)
	I("HX_CONTAINER_SPEED_UP defined.");
#endif
#if defined(HX_TP_TRIGGER_LCM_RST)
	I("HX_TP_TRIGGER_LCM_RST defined.");
#endif
#if defined(HX_0F_DEBUG)
	I("HX_0F_DEBUG defined.");
#endif
#if defined(BUS_R_DLEN)
	I("BUS_R_DLEN defined : %d.", BUS_R_DLEN);
#endif
#if defined(BUS_W_DLEN)
	I("BUS_W_DLEN defined : %d.", BUS_W_DLEN);
#endif
#if defined(HX_BOOT_UPGRADE)
	I("HX_BOOT_UPGRADE defined.");
#endif
#if defined(BOOT_UPGRADE_FWNAME)
	I("BOOT_UPGRADE_FWNAME defined : %s.", BOOT_UPGRADE_FWNAME);
#endif
#if defined(LINUX_VERSION_CODE)
	I("Linux version : %d.%d.%d", LINUX_VERSION_CODE >> 16,
		LINUX_VERSION_CODE >> 8 & 0xff, LINUX_VERSION_CODE & 0xff);
#endif
#if defined(HIMAX_DRIVER_VER)
	I("HIMAX_DRIVER_VER defined : %s.", HIMAX_DRIVER_VER);
#endif
#if defined(HX_HID_PM)
	I("HX_HID_PM defined.");
#endif
#if defined(HX_STRESS_SELF_TEST)
	I("HX_STRESS_SELF_TEST defined.");
#endif
#if defined(HX_SMART_WAKEUP)
	I("HX_SMART_WAKEUP defined.");
#endif
#if defined(HX_GESTURE_TRACK)
	I("HX_GESTURE_TRACK defined.");
#endif
}

int himax_chip_suspend(struct himax_ts_data *ts)
{
	if (ts->suspended) {
		I("Already suspended, skip...");
		goto END;
	} else {
		ts->suspended = true;
	}

	I("enter");
	g_core_fp.fp_suspend_proc(ts->suspended);
	if (ts->SMWP_enable) {
		if (g_core_fp.fp_0f_overlay != NULL)
			g_core_fp.fp_0f_overlay(2, 0);

		if (g_core_fp._ap_notify_fw_sus != NULL)
			g_core_fp._ap_notify_fw_sus(1);
		atomic_set(&ts->suspend_mode, 1);
		ts->pre_finger_mask = 0;
		I("SMART WAKE UP enable, reject suspend");
		goto END;
	}

	himax_int_enable(0);

	if (g_core_fp.fp_suspend_ic_action != NULL)
		g_core_fp.fp_suspend_ic_action();

	if (!ts->use_irq) {
		int32_t cancel_state;

		cancel_state = cancel_work_sync(&ts->work);
		if (cancel_state)
			himax_int_enable(1);
	}

	/*ts->first_pressed = 0;*/
	atomic_set(&ts->suspend_mode, 1);
	ts->pre_finger_mask = 0;

	if (ts->pdata)
		if (ts->pdata->powerOff3V3 && ts->pdata->power)
			ts->pdata->power(0);

END:
	// hx_report_all_leave_event(ts);
	hx_hid_remove(ts);
	I("END");

	return 0;
}

int himax_chip_resume(struct himax_ts_data *ts)
{
	int ret = 0;

	if ((ts->suspended == false) && (ts->resume_success == true)) {
		I("Already resumed, skip...");
		goto END;
	} else {
		ts->suspended = false;
	}
	ts->resume_success = false;

	I("enter");
#if defined(HX_EXCP_RECOVERY)
	/* continuous N times record, not total N times. */
	g_zero_event_count = 0;
#endif

	atomic_set(&ts->suspend_mode, 0);
	ts->diag_cmd = 0;
	if (ts->SMWP_enable)
		himax_int_enable(0);
	if (ts->pdata)
		if (ts->pdata->powerOff3V3 && ts->pdata->power)
			ts->pdata->power(1);
#if defined(HX_RST_PIN_FUNC) && defined(HX_RESUME_HW_RESET)
	if (g_core_fp.fp_ic_reset != NULL)
		g_core_fp.fp_ic_reset(false, false);
#endif

	g_core_fp.fp_resume_proc(ts->suspended);
	// hx_report_all_leave_event(ts);
	if (ts->resume_success) {
		hx_hid_probe(ts);
		himax_int_enable(1);
	} else {
		E("resume failed!");
		ret = -ECANCELED;
	}
/*
 *#if defined(HX_ZERO_FLASH) && defined(HX_RESUME_SET_FW)
 *ESCAPE_0F_UPDATE:
 *#*endif
 */
END:

	I("END");
	return ret;
}

int himax_suspend(struct device *dev)
{
	struct himax_ts_data *ts = dev_get_drvdata(dev);

	I("enter");
	if (!ts->initialized) {
		E("init not ready, skip!");
		return -ECANCELED;
	}
	himax_chip_suspend(ts);
	return 0;
}

// #if !defined(HX_CONTAINER_SPEED_UP)
int himax_resume(struct device *dev)
{
	int ret = 0;
	struct himax_ts_data *ts = dev_get_drvdata(dev);

	I("enter");
	/*
	 *	wait until device resume for TDDI
	 *	TDDI: Touch and display Driver IC
	 */
	if (!ts->initialized) {
#if !defined(CONFIG_FB)
		if (himax_chip_init())
			return -ECANCELED;
#else
		E("init not ready, skip!");
		return -ECANCELED;
#endif
	}
	ret = himax_chip_resume(ts);
	if (ret < 0) {
		E("resume failed!");
#if defined(HX_DELAYED_RESUME_RECOVERY)
		I("retry resume");
		schedule_delayed_work(&himax_resume_delayed_work,
			msecs_to_jiffies(ts->pdata->ic_resume_delay));
#elif defined(HX_EXCP_RECOVERY)
		E("try int rescue");
		himax_int_enable(1);
#endif
	}

	return ret;
}
// #endif

#if defined(CONFIG_PM_SLEEP)
static const struct dev_pm_ops hx_hid_pm = {
	.suspend = himax_suspend,
	.resume = himax_resume,
	.restore = himax_resume,
};
#define HX_HID_PM (&hx_hid_pm)
#else
#define HX_HID_PM NULL
#endif

#if defined(CONFIG_OF)
static const struct of_device_id himax_match_table[] = {
	{ .compatible = "hid-over-hx-spi" },
	{},
};
MODULE_DEVICE_TABLE(of, himax_match_table);
#define himax_match_table of_match_ptr(himax_match_table)
#else
#define himax_match_table NULL
#endif

#ifdef CONFIG_ACPI
static const struct acpi_device_id hx_acpi_spi_match[] = {
	{ "HXSPIHID", 0 }, // _CID name should be "HXSPIHID"
	{ },
};
MODULE_DEVICE_TABLE(acpi, hx_acpi_spi_match);
#define hx_acpi_spi_table ACPI_PTR(hx_acpi_spi_match)
#else
#define hx_acpi_spi_table NULL
#endif

static struct spi_driver himax_hid_over_spi_driver = {
	.driver = {
		.name =		himax_dev_name,
		.owner =	THIS_MODULE,
		.pm	= HX_HID_PM,
		.of_match_table = himax_match_table,
		.acpi_match_table = hx_acpi_spi_table,
	},
	.probe =	himax_spi_drv_probe,
	.remove =	himax_spi_drv_remove,
};

int himax_spi_drv_init(void)
{
	int ret = -ENODEV;

	I("Himax touch panel driver for HID init");
	D("Himax check double loading");
	if (g_module_ref_cnt++ > 0) {
		I("Himax driver has been loaded! ignoring....");
		return ret;
	}
	print_config();
	ret = spi_register_driver(&himax_hid_over_spi_driver);

	return ret;
}

void himax_spi_drv_exit(void)
{
	spi_unregister_driver(&himax_hid_over_spi_driver);
}
