// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "apu_power_table.h"

/* opp, mW */
struct apu_opp_info vpu_power_table[APU_OPP_NUM] = {
	{APU_OPP_0, 361}, /* 0.775v x 832MHz */
	{APU_OPP_1, 296}, /* 0.750v x 728MHz */
	{APU_OPP_2, 221}, /* 0.700v x 624MHz */
	{APU_OPP_3, 160}, /* 0.650v x 525MHz */
	{APU_OPP_4,  93}, /* 0.600v x 358MHz */
	{APU_OPP_5,  66}, /* 0.575v x 275MHz */
};

/* opp, mW */
struct apu_opp_info mdla_power_table[APU_OPP_NUM] = {
	{APU_OPP_0, 450}, /* 0.800v x 960MHz */
	{APU_OPP_1, 342}, /* 0.750v x 832MHz */
	{APU_OPP_2, 247}, /* 0.700v x 688MHz */
	{APU_OPP_3, 169}, /* 0.650v x 546MHz */
	{APU_OPP_4, 101}, /* 0.600v x 385MHz */
	{APU_OPP_5,  75}, /* 0.575v x 312MHz */
};

struct apu_opp_info top_power_table[APU_OPP_NUM] = {
	{APU_OPP_0, 258}, /* 0.775v x 728MHz */
	{APU_OPP_1, 207}, /* 0.750v x 624MHz */
	{APU_OPP_2, 144}, /* 0.700v x 500MHz */
	{APU_OPP_3,  78}, /* 0.650v x 312MHz */
	{APU_OPP_4,  50}, /* 0.600v x 238MHz */
	{APU_OPP_5,  41}, /* 0.575v x 208MHz */
};
