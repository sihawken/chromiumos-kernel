/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __HX_INSPECT_H__
#define __HX_INSPECT_H__

#include "hid-himax-83102j.h"

enum THP_INSPECTION_ENUM {
	HX_OPEN,
	HX_MICRO_OPEN,
	HX_SHORT,
	HX_SC,
	HX_WT_NOISE,
	HX_ABS_NOISE,
	HX_RAWDATA,
	HX_BPN_RAWDATA,
	HX_SORTING,

	HX_GAPTEST_RAW,
	/*HX_GAPTEST_RAW_X,*/
	/*HX_GAPTEST_RAW_Y,*/

	HX_ACT_IDLE_NOISE,
	HX_ACT_IDLE_RAWDATA,
	HX_ACT_IDLE_BPN_RAWDATA,
/*LPWUG test must put after Normal test*/
	HX_LP_WT_NOISE,
	HX_LP_ABS_NOISE,
	HX_LP_RAWDATA,
	HX_LP_BPN_RAWDATA,

	HX_LP_IDLE_NOISE,
	HX_LP_IDLE_RAWDATA,
	HX_LP_IDLE_BPN_RAWDATA,

	HX_BACK_NORMAL,/*Must put in the end*/
};

/*Himax DataType*/
#define HIMAX_DATA_SORTING            0x0A
#define HIMAX_DATA_OPEN               0x0B
#define HIMAX_DATA_MICRO_OPEN         0x0C
#define HIMAX_DATA_SHORT              0x0A
#define HIMAX_DATA_RAWDATA            0x0A
#define HIMAX_DATA_NOISE              0x0F
#define HIMAX_DATA_BACK_NORMAL        0x00
#define HIMAX_DATA_LP_RAWDATA      0x0C
#define HIMAX_DATA_LP_NOISE        0x0F
#define HIMAX_DATA_ACT_IDLE_RAWDATA   0x0A
#define HIMAX_DATA_ACT_IDLE_NOISE     0x0F
#define HIMAX_DATA_LP_IDLE_RAWDATA 0x0A
#define HIMAX_DATA_LP_IDLE_NOISE   0x0F

enum HIMAX_DATA_TYPE_ENUM {
	HIMAX_DATA_SORTING_ENUM,
	HIMAX_DATA_OPEN_ENUM,
	HIMAX_DATA_MICRO_OPEN_ENUM,
	HIMAX_DATA_SHORT_ENUM,
	HIMAX_DATA_RAWDATA_ENUM,
	HIMAX_DATA_NOISE_ENUM,
	HIMAX_DATA_BACK_NORMAL_ENUM,
	HIMAX_DATA_LP_RAWDATA_ENUM,
	HIMAX_DATA_LP_NOISE_ENUM,
	HIMAX_DATA_ACT_IDLE_RAWDATA_ENUM,
	HIMAX_DATA_ACT_IDLE_NOISE_ENUM,
	HIMAX_DATA_LP_IDLE_RAWDATA_ENUM,
	HIMAX_DATA_LP_IDLE_NOISE_ENUM,
	HIMAX_DATA_TYPE_MAX_ENUM
};

enum HX_INSP_TEST_ERR_ENUM {
	/* OK */
	HX_INSP_OK = 0,

	/* FAIL */
	HX_INSP_FAIL = 1,

	/* Memory allocate errors */
	HX_INSP_MEMALLCTFAIL = 1 << 1,

	/* Abnormal screen state */
	HX_INSP_ESCREEN = 1 << 2,

	/* Out of specification */
	HX_INSP_ESPEC = 1 << 3,

	/* Criteria file error*/
	HX_INSP_EFILE = 1 << 4,

	/* Switch mode error*/
	HX_INSP_ESWITCHMODE = 1 << 5,

	/* Get raw data errors */
	HX_INSP_EGETRAW = 1 << 6,
};


#endif
