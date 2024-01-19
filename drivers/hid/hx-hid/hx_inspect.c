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


#include "hx_inspect.h"

#define HIMAX_BS_RAWDATA     8
#define HIMAX_BS_NOISE       8
#define HIMAX_BS_OPENSHORT   0
#define	HIMAX_BS_LPWUG       1
#define	HIMAX_BS_LP_IDLE     1
#define	HIMAX_BS_ACT_IDLE    1

#define	HIMAX_NOISEFRAME                      60
#define HIMAX_NORMAL_IDLE_RAWDATA_NOISEFRAME  10
#define HIMAX_LP_RAWDATAFRAME              1
#define HIMAX_LP_NOISEFRAME                1
#define HIMAX_LP_IDLE_RAWDATAFRAME         1
#define HIMAX_LP_IDLE_NOISEFRAME           1

#define HIMAX_OTHERSFRAME		2

#define	HIMAX_UNIFMAX			500

/*Himax MP Password*/
#define	HIMAX_PWD_OPEN_START          0x7777
#define	HIMAX_PWD_OPEN_END            0x8888
#define	HIMAX_PWD_SHORT_START         0x1111
#define	HIMAX_PWD_SHORT_END           0x3333
#define	HIMAX_PWD_RAWDATA_START       0x0000
#define	HIMAX_PWD_RAWDATA_END         0x9999
#define	HIMAX_PWD_NOISE_START         0x0000
#define	HIMAX_PWD_NOISE_END           0x9999
#define	HIMAX_PWD_SORTING_START       0xAAAA
#define	HIMAX_PWD_SORTING_END         0xCCCC

#define HIMAX_PWD_ACT_IDLE_START      0x2222
#define HIMAX_PWD_ACT_IDLE_END        0x4444

#define HIMAX_PWD_LP_START         0x5555
#define HIMAX_PWD_LP_END           0x6666

#define HIMAX_PWD_LP_IDLE_START    0x5050
#define HIMAX_PWD_LP_IDLE_END      0x6060

/*Himax Data Ready Password*/
#define	HIMAX_DATA_PWD       0x5AA5

/*Inspection register*/
#define HIMAX_ADDR_NORMAL_NOISE_THX   0x1000708C
#define HIMAX_ADDR_LPWUG_NOISE_THX    0x10007090
#define HIMAX_ADDR_NOISE_SCALE        0x10007094
#define HIMAX_ADDR_RECAL_THX          0x10007090
#define HIMAX_ADDR_PALM_NUM           0x100070A8
#define HIMAX_ADDR_WEIGHT_SUP         0x100072C8
#define HIMAX_ADDR_NORMAL_WEIGHT_A    0x1000709C
#define HIMAX_ADDR_LPWUG_WEIGHT_A     0x100070A0
#define HIMAX_ADDR_WEIGHT_B           0x10007094
#define HIMAX_ADDR_MAX_DC             0x10007FC8
#define HIMAX_ADDR_SKIP_FRAME         0x100070F4
#define HIMAX_ADDR_NEG_NOISE_SUP      0x10007FD8
#define HIMAX_DATA_NEG_NOISE          0x7F0C0000

/*Need to map THP_INSPECTION_ENUM*/
static char *g_himax_inspection_mode[] = {
	"HIMAX_OPEN",
	"HIMAX_MICRO_OPEN",
	"HIMAX_SHORT",
	"HIMAX_SC",
	"HIMAX_WEIGHT_NOISE",
	"HIMAX_ABS_NOISE",
	"HIMAX_RAWDATA",
	"HIMAX_BPN_RAWDATA",
	"HIMAX_SORTING",
	"HIMAX_GAPTEST_RAW",
	/*"HIMAX_GAPTEST_RAW_X",*/
	/*"HIMAX_GAPTEST_RAW_Y",*/

	"HIMAX_ACT_IDLE_NOISE",
	"HIMAX_ACT_IDLE_RAWDATA",
	"HIMAX_ACT_IDLE_BPN_RAWDATA",

	"HIMAX_LPWUG_WEIGHT_NOISE",
	"HIMAX_LPWUG_ABS_NOISE",
	"HIMAX_LPWUG_RAWDATA",
	"HIMAX_LPWUG_BPN_RAWDATA",

	"HIMAX_LPWUG_IDLE_NOISE",
	"HIMAX_LPWUG_IDLE_RAWDATA",
	"HIMAX_LPWUG_IDLE_BPN_RAWDATA",

	"HIMAX_BACK_NORMAL",
	NULL
};

enum HX_INSPT_SETTING_IDX {
	RAW_BS_FRAME = 0,
	NOISE_BS_FRAME,
	ACT_IDLE_BS_FRAME,
	LP_BS_FRAME,
	LP_IDLE_BS_FRAME,

	NFRAME,
	IDLE_NFRAME,
	LP_RAW_NFRAME,
	LP_NOISE_NFRAME,
	LP_IDLE_RAW_NFRAME,
	LP_IDLE_NOISE_NFRAME,
	NFRAME_MAX,
};

static s32 g_hx_inspt_setting_val[NFRAME_MAX] = {0};

static const u16 g_hx_data_type[HIMAX_DATA_TYPE_MAX_ENUM] = {
	HIMAX_DATA_SORTING,
	HIMAX_DATA_OPEN,
	HIMAX_DATA_MICRO_OPEN,
	HIMAX_DATA_SHORT,
	HIMAX_DATA_RAWDATA,
	HIMAX_DATA_NOISE,
	HIMAX_DATA_BACK_NORMAL,
	HIMAX_DATA_LP_RAWDATA,
	HIMAX_DATA_LP_NOISE,
	HIMAX_DATA_ACT_IDLE_RAWDATA,
	HIMAX_DATA_ACT_IDLE_NOISE,
	HIMAX_DATA_LP_IDLE_RAWDATA,
	HIMAX_DATA_LP_IDLE_NOISE,
};

static int hx_switch_mode_inspection(struct himax_ts_data *ts, int mode)
{
	union {
		u32 word;
		u8 byte[4];
	} data = {0};

	I("Entering");

	/*Stop Handshaking*/
	himax_mcu_register_write(ts, HIMAX_SRAM_ADR_RAWDATA_ADDR, data.byte, 4);

	/*Switch Mode*/
	switch (mode) {
	case HX_SORTING:
		data.word = cpu_to_le32(HIMAX_PWD_SORTING_START);
		break;
	case HX_OPEN:
		data.word = cpu_to_le32(HIMAX_PWD_OPEN_START);
		break;
	case HX_MICRO_OPEN:
		data.word = cpu_to_le32(HIMAX_PWD_OPEN_START);
		break;
	case HX_SHORT:
		data.word = cpu_to_le32(HIMAX_PWD_SHORT_START);
		break;

	case HX_GAPTEST_RAW:
	case HX_RAWDATA:
	case HX_BPN_RAWDATA:
	case HX_SC:
		data.word = cpu_to_le32(HIMAX_PWD_RAWDATA_START);
		break;

	case HX_WT_NOISE:
	case HX_ABS_NOISE:
		data.word = cpu_to_le32(HIMAX_PWD_NOISE_START);
		break;

	case HX_ACT_IDLE_RAWDATA:
	case HX_ACT_IDLE_BPN_RAWDATA:
	case HX_ACT_IDLE_NOISE:
		data.word = cpu_to_le32(HIMAX_PWD_ACT_IDLE_START);
		break;

	case HX_LP_RAWDATA:
	case HX_LP_BPN_RAWDATA:
	case HX_LP_ABS_NOISE:
	case HX_LP_WT_NOISE:
		data.word = cpu_to_le32(HIMAX_PWD_LP_START);
		break;
	case HX_LP_IDLE_RAWDATA:
	case HX_LP_IDLE_BPN_RAWDATA:
	case HX_LP_IDLE_NOISE:
		data.word = cpu_to_le32(HIMAX_PWD_LP_IDLE_START);
		break;

	default:
		I("Nothing to be done!");
		break;
	}

	himax_mcu_assign_sorting_mode(ts, data.byte);
	I("End of setting!");

	return 0;
}

void himax_switch_data_type(struct himax_ts_data *ts, u32 type)
{
	u32 datatype = 0x00;

	I("Expected type[%d]=%s",
	  type, g_himax_inspection_mode[type]);

	switch (type) {
	case HX_SORTING:
		datatype = g_hx_data_type[HIMAX_DATA_SORTING_ENUM];
		break;
	case HX_OPEN:
		datatype = g_hx_data_type[HIMAX_DATA_OPEN_ENUM];
		break;
	case HX_MICRO_OPEN:
		datatype = g_hx_data_type[HIMAX_DATA_MICRO_OPEN_ENUM];
		break;
	case HX_SHORT:
		datatype = g_hx_data_type[HIMAX_DATA_SHORT_ENUM];
		break;
	case HX_RAWDATA:
	case HX_BPN_RAWDATA:
	case HX_SC:
	case HX_GAPTEST_RAW:
		datatype = g_hx_data_type[HIMAX_DATA_RAWDATA_ENUM];
		break;

	case HX_WT_NOISE:
	case HX_ABS_NOISE:
		datatype = g_hx_data_type[HIMAX_DATA_NOISE_ENUM];
		break;
	case HX_BACK_NORMAL:
		datatype = g_hx_data_type[HIMAX_DATA_BACK_NORMAL_ENUM];
		break;
	case HX_ACT_IDLE_RAWDATA:
	case HX_ACT_IDLE_BPN_RAWDATA:
		datatype = g_hx_data_type[HIMAX_DATA_ACT_IDLE_RAWDATA_ENUM];
		break;
	case HX_ACT_IDLE_NOISE:
		datatype = HIMAX_DATA_ACT_IDLE_NOISE;
		break;

	case HX_LP_RAWDATA:
	case HX_LP_BPN_RAWDATA:
		datatype = g_hx_data_type[HIMAX_DATA_LP_RAWDATA_ENUM];
		break;
	case HX_LP_WT_NOISE:
	case HX_LP_ABS_NOISE:
		datatype = g_hx_data_type[HIMAX_DATA_LP_NOISE_ENUM];
		break;
	case HX_LP_IDLE_RAWDATA:
	case HX_LP_IDLE_BPN_RAWDATA:
		datatype = g_hx_data_type[HIMAX_DATA_LP_IDLE_RAWDATA_ENUM];
		break;
	case HX_LP_IDLE_NOISE:
		datatype = g_hx_data_type[HIMAX_DATA_LP_IDLE_NOISE_ENUM];
		break;

	default:
		E("Wrong type=%d", type);
		break;
	}
	himax_mcu_diag_register_set(ts, datatype);
}

static void hx_bank_search_set(struct himax_ts_data *ts, u32 n_frame,
			       u32 checktype)
{
	union {
		u32 word;
		u8 byte[4];
	} data = {0};

	/*skip frame 0x100070F4*/
	himax_mcu_register_read(ts, HIMAX_ADDR_SKIP_FRAME, data.byte, 4);

	switch (checktype) {
	case HX_ACT_IDLE_RAWDATA:
	case HX_ACT_IDLE_BPN_RAWDATA:
	case HX_ACT_IDLE_NOISE:
		if (g_hx_inspt_setting_val[ACT_IDLE_BS_FRAME] > 0)
			data.byte[0] = g_hx_inspt_setting_val[ACT_IDLE_BS_FRAME];
		else
			data.byte[0] = HIMAX_BS_ACT_IDLE;
		break;
	case HX_LP_RAWDATA:
	case HX_LP_BPN_RAWDATA:
	case HX_LP_ABS_NOISE:
	case HX_LP_WT_NOISE:
		if (g_hx_inspt_setting_val[LP_BS_FRAME] > 0)
			data.byte[0] = g_hx_inspt_setting_val[LP_BS_FRAME];
		else
			data.byte[0] = HIMAX_BS_LPWUG;
		break;
	case HX_LP_IDLE_RAWDATA:
	case HX_LP_IDLE_BPN_RAWDATA:
	case HX_LP_IDLE_NOISE:
		if (g_hx_inspt_setting_val[LP_IDLE_BS_FRAME] > 0)
			data.byte[0] = g_hx_inspt_setting_val[LP_IDLE_BS_FRAME];
		else
			data.byte[0] = HIMAX_BS_LP_IDLE;
		break;
	case HX_RAWDATA:
	case HX_BPN_RAWDATA:
	case HX_SC:
		if (g_hx_inspt_setting_val[RAW_BS_FRAME] > 0)
			data.byte[0] = g_hx_inspt_setting_val[RAW_BS_FRAME];
		else
			data.byte[0] = HIMAX_BS_RAWDATA;
		break;
	case HX_WT_NOISE:
	case HX_ABS_NOISE:
		if (g_hx_inspt_setting_val[NOISE_BS_FRAME] > 0)
			data.byte[0] = g_hx_inspt_setting_val[NOISE_BS_FRAME];
		else
			data.byte[0] = HIMAX_BS_NOISE;
		break;
	default:
		data.byte[0] = HIMAX_BS_OPENSHORT;
		break;
	}

	himax_mcu_register_write(ts, HIMAX_ADDR_SKIP_FRAME, data.byte, 4);
}

static void hx_neg_noise_sup(struct himax_ts_data *ts, u8 *data)
{
	union {
		u32 word;
		u8 byte[4];
	} tmp_data = {0};

	/*0x10007FD8 Check support negative value or not */
	himax_mcu_register_read(ts, HIMAX_ADDR_NEG_NOISE_SUP, tmp_data.byte, 4);

	if ((tmp_data.byte[3] & 0x04) == 0x04) {
		tmp_data.word = cpu_to_le32(HIMAX_DATA_NEG_NOISE);
		data[2] = tmp_data.byte[2]; data[3] = tmp_data.byte[3];
	} else {
		I("Not support negative noise");
	}
}

static void hx_set_N_frame(struct himax_ts_data *ts, u32 n_frame,
			   u32 checktype)
{
	union {
		u32 word;
		u8 byte[4];
	} data = {0};

	hx_bank_search_set(ts, n_frame, checktype);

	/*IIR MAX - 0x10007294*/
	data.word = cpu_to_le32(n_frame);
	himax_mcu_register_write(ts, HIMAX_FW_ADDR_SET_FRAME_ADDR, data.byte, 4);

	if (checktype == HX_WT_NOISE ||
	    checktype == HX_ABS_NOISE ||
		checktype == HX_LP_WT_NOISE ||
		checktype == HX_LP_ABS_NOISE)
		hx_neg_noise_sup(ts, data.byte);
	I("Now N frame Value=0x%X",
	  le32_to_cpu(data.word));

	himax_mcu_register_write(ts, HIMAX_FW_ADDR_SET_FRAME_ADDR, data.byte, 4);
}

static u32 hx_check_mode(struct himax_ts_data *ts, u8 checktype)
{
	int ret = 0;
	union {
		u32 word;
		u8 byte[4];
	} tmp_data = {0};
	u16 wait_pwd = {0};

	switch (checktype) {
	case HX_SORTING:
		wait_pwd = HIMAX_PWD_SORTING_END;
		break;
	case HX_OPEN:
		wait_pwd = HIMAX_PWD_OPEN_END;
		break;
	case HX_MICRO_OPEN:
		wait_pwd = HIMAX_PWD_OPEN_END;
		break;
	case HX_SHORT:
		wait_pwd = HIMAX_PWD_SHORT_END;
		break;
	case HX_RAWDATA:
	case HX_BPN_RAWDATA:
	case HX_SC:
	case HX_GAPTEST_RAW:
		wait_pwd = HIMAX_PWD_RAWDATA_END;
		break;

	case HX_WT_NOISE:
	case HX_ABS_NOISE:
		wait_pwd = HIMAX_PWD_NOISE_END;
		break;

	case HX_ACT_IDLE_RAWDATA:
	case HX_ACT_IDLE_BPN_RAWDATA:
	case HX_ACT_IDLE_NOISE:
		wait_pwd = HIMAX_PWD_ACT_IDLE_END;
		break;

	case HX_LP_RAWDATA:
	case HX_LP_BPN_RAWDATA:
	case HX_LP_ABS_NOISE:
	case HX_LP_WT_NOISE:
		wait_pwd = HIMAX_PWD_LP_END;
		break;
	case HX_LP_IDLE_RAWDATA:
	case HX_LP_IDLE_BPN_RAWDATA:
	case HX_LP_IDLE_NOISE:
		wait_pwd = HIMAX_PWD_LP_IDLE_END;
		break;

	default:
		E("Wrong type=%d", checktype);
		break;
	}

	
	ret = himax_mcu_check_sorting_mode(ts, tmp_data.byte);
	if (ret != 0)
		return ret;
	
	if ((le32_to_cpu(tmp_data.word) & 0xFFFF) == wait_pwd) {
		I("It had been changed to [%d]=%s",
		  checktype, g_himax_inspection_mode[checktype]);
		return 0;
	} else {
		return 1;
	}
}

static u32 hx_wait_sorting_mode(struct himax_ts_data *ts,
				u8 checktype)
{
	int count = 0;
	union {
		u32 word;
		u8 byte[4];
	} data = {0};
	u16 wait_pwd = {0};


	switch (checktype) {
	case HX_SORTING:
		wait_pwd = HIMAX_PWD_SORTING_END;
		break;
	case HX_OPEN:
		wait_pwd = HIMAX_PWD_OPEN_END;
		break;
	case HX_MICRO_OPEN:
		wait_pwd = HIMAX_PWD_OPEN_END;
		break;
	case HX_SHORT:
		wait_pwd = HIMAX_PWD_SHORT_END;
		break;
	case HX_RAWDATA:
	case HX_BPN_RAWDATA:
	case HX_SC:
	case HX_GAPTEST_RAW:
		wait_pwd = HIMAX_PWD_RAWDATA_END;
		break;
	case HX_WT_NOISE:
	case HX_ABS_NOISE:
		wait_pwd = HIMAX_PWD_NOISE_END;
		break;
	case HX_ACT_IDLE_RAWDATA:
	case HX_ACT_IDLE_BPN_RAWDATA:
	case HX_ACT_IDLE_NOISE:
		wait_pwd = HIMAX_PWD_ACT_IDLE_END;
		break;

	case HX_LP_RAWDATA:
	case HX_LP_BPN_RAWDATA:
	case HX_LP_ABS_NOISE:
	case HX_LP_WT_NOISE:
		wait_pwd = HIMAX_PWD_LP_END;
		break;
	case HX_LP_IDLE_RAWDATA:
	case HX_LP_IDLE_BPN_RAWDATA:
	case HX_LP_IDLE_NOISE:
		wait_pwd = HIMAX_PWD_LP_IDLE_END;
		break;

	default:
		I("No Change Mode and now type=%d", checktype);
		break;
	}
	I("NowType[%d] = %s, Expected=0x%04X",
	  checktype, g_himax_inspection_mode[checktype],
		 wait_pwd);
	do {
		himax_mcu_check_sorting_mode(ts, data.byte);
		if ((le32_to_cpu(data.word) & 0xFFFF) == wait_pwd)
			return HX_INSP_OK;

		himax_mcu_register_read(ts, HIMAX_FW_ADDR_CHK_FW_STATUS, data.byte, 4);

		himax_mcu_register_read(ts, HIMAX_FW_ADDR_FLAG_RESET_EVENT, data.byte, 4);

		himax_mcu_register_read(ts, HIMAX_FW_ADDR_FW_DBG_MSG_ADDR, data.byte, 4);


		count++;
		usleep_range(50000, 50001);
	} while (count < 10);

	return HX_INSP_ESWITCHMODE;
}

void himax_self_test(struct work_struct *work)
{
	struct himax_ts_data *ts = container_of(work, struct himax_ts_data,
			work_self_test.work);
	u32 checktype = ts->hid_req_cfg.self_test_type;
	s32 n_frame = 0;
	u32 ret_val = 0;
	int check_sort_sts = 0;
	int switch_mode_cnt = 0;

	check_sort_sts = hx_check_mode(ts, checktype);
	if (check_sort_sts < 0) {
		ret_val = HX_INSP_ESWITCHMODE;
		ts->hid_req_cfg.handshake_get = HID_SELF_TEST_ERROR;
		goto END;
	}

	if (check_sort_sts) {
		I("Need Change Mode, target=%s",
		  g_himax_inspection_mode[checktype]);
SWITCH_MODE:
		hx83102j_sense_off(ts, true);

		hx_switch_mode_inspection(ts, checktype);

		switch (checktype) {
		case HX_WT_NOISE:
		case HX_ABS_NOISE:
			if (g_hx_inspt_setting_val[NFRAME] > 0)
				n_frame = g_hx_inspt_setting_val[NFRAME];
			else
				n_frame = HIMAX_NOISEFRAME;
			break;
		case HX_ACT_IDLE_RAWDATA:
		case HX_ACT_IDLE_NOISE:
		case HX_ACT_IDLE_BPN_RAWDATA:
			if (g_hx_inspt_setting_val[IDLE_NFRAME] > 0)
				n_frame = g_hx_inspt_setting_val[IDLE_NFRAME];
			else
				n_frame = HIMAX_NORMAL_IDLE_RAWDATA_NOISEFRAME;
			break;
		case HX_LP_RAWDATA:
		case HX_LP_BPN_RAWDATA:
			if (g_hx_inspt_setting_val[LP_RAW_NFRAME] > 0)
				n_frame = g_hx_inspt_setting_val[LP_RAW_NFRAME];
			else
				n_frame = HIMAX_LP_RAWDATAFRAME;
			break;
		case HX_LP_WT_NOISE:
		case HX_LP_ABS_NOISE:
			if (g_hx_inspt_setting_val[LP_NOISE_NFRAME] > 0)
				n_frame =
					g_hx_inspt_setting_val[LP_NOISE_NFRAME];
			else
				n_frame = HIMAX_LP_NOISEFRAME;
			break;
		case HX_LP_IDLE_RAWDATA:
		case HX_LP_IDLE_BPN_RAWDATA:
			if (g_hx_inspt_setting_val[LP_IDLE_RAW_NFRAME] > 0)
				n_frame =
				g_hx_inspt_setting_val[LP_IDLE_RAW_NFRAME];
			else
				n_frame = HIMAX_LP_IDLE_RAWDATAFRAME;
			break;
		case HX_LP_IDLE_NOISE:
			if (g_hx_inspt_setting_val[LP_IDLE_NOISE_NFRAME] > 0)
				n_frame =
				g_hx_inspt_setting_val[LP_IDLE_NOISE_NFRAME];
			else
				n_frame = HIMAX_LP_IDLE_NOISEFRAME;
			break;
		default:
			n_frame = HIMAX_OTHERSFRAME;
		}
		hx_set_N_frame(ts, n_frame, checktype);
		hx83102j_sense_on(ts, 1);
	}

	ret_val = hx_wait_sorting_mode(ts, checktype);
	if (ret_val) {
		if (ret_val == HX_INSP_ESWITCHMODE && switch_mode_cnt < 3) {
			switch_mode_cnt++;
			himax_mcu_ic_reset(ts, false, false);
			goto SWITCH_MODE;
		}
		E("himax_wait_sorting_mode FAIL");
		ts->hid_req_cfg.handshake_get = HID_SELF_TEST_ERROR;
		goto END;
	}
	himax_switch_data_type(ts, checktype);

	ts->hid_req_cfg.handshake_get = HID_SELF_TEST_FINISH;
END:
	mutex_unlock(&ts->hid_ioctl_lock);
}

int himax_get_data(struct himax_ts_data *ts, u8 *data, s32 len)
{
	int get_raw_rlst;

	get_raw_rlst = himax_mcu_get_DSRAM_data(ts, data, false);

	if (!get_raw_rlst)
		return HX_INSP_OK;
	else
		return HX_INSP_EGETRAW;
}
