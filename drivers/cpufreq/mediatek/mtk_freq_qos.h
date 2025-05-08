//SPDX-License-Identifier: MediaTekProprietary
/*
* Copyright Statement:
* This software/firmware and related documentation ("MediaTek Software") are
* protected under relevant copyright laws. The information contained herein
* is confidential and proprietary to MediaTek Inc. and/or its licensors.
* Without the prior written permission of MediaTek inc. and/or its licensors,
* any reproduction, modification, use or disclosure of MediaTek Software,
* and information contained herein, in whole or in part, shall be strictly prohibited.
*
* Copyright  (c) 2023 MediaTek Inc. All rights reserved.
*
* BY OPENING THIS FILE, RECEIVER HEREBY UNEQUIVOCALLY ACKNOWLEDGES AND AGREES
* THAT THE SOFTWARE/FIRMWARE AND ITS DOCUMENTATIONS ("MEDIATEK SOFTWARE")
* RECEIVED FROM MEDIATEK AND/OR ITS REPRESENTATIVES ARE PROVIDED TO RECEIVER ON
* AN "AS-IS" BASIS ONLY. MEDIATEK EXPRESSLY DISCLAIMS ANY AND ALL WARRANTIES,
* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE IMPLIED WARRANTIES OF
* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE OR NONINFRINGEMENT.
* NEITHER DOES MEDIATEK PROVIDE ANY WARRANTY WHATSOEVER WITH RESPECT TO THE
* SOFTWARE OF ANY THIRD PARTY WHICH MAY BE USED BY, INCORPORATED IN, OR
* SUPPLIED WITH THE MEDIATEK SOFTWARE, AND RECEIVER AGREES TO LOOK ONLY TO SUCH
* THIRD PARTY FOR ANY WARRANTY CLAIM RELATING THERETO. RECEIVER EXPRESSLY ACKNOWLEDGES
* THAT IT IS RECEIVER'S SOLE RESPONSIBILITY TO OBTAIN FROM ANY THIRD PARTY ALL PROPER LICENSESss
* CONTAINED IN MEDIATEK SOFTWARE. MEDIATEK SHALL ALSO NOT BE RESPONSIBLE FOR ANY MEDIATEK
* SOFTWARE RELEASES MADE TO RECEIVER'S SPECIFICATION OR TO CONFORM TO A PARTICULAR
* STANDARD OR OPEN FORUM. RECEIVER'S SOLE AND EXCLUSIVE REMEDY AND MEDIATEK'S ENTIRE AND
* CUMULATIVE LIABILITY WITH RESPECT TO THE MEDIATEK SOFTWARE RELEASED HEREUNDER WILL BE,
* AT MEDIATEK'S OPTION, TO REVISE OR REPLACE THE MEDIATEK SOFTWARE AT ISSUE,
* OR REFUND ANY SOFTWARE LICENSE FEES OR SERVICE CHARGE PAID BY RECEIVER TO
* MEDIATEK FOR SUCH MEDIATEK SOFTWARE AT ISSUE.
* The following software/firmware and/or related documentation ("MediaTek Software")
* have been modified by MediaTek Inc. All revisions are subject to any receiver's
* applicable license agreements with MediaTek Inc.
*/

#include <linux/kallsyms.h>
#include <linux/pm_qos.h>
#include <linux/types.h>
#include <linux/list.h>

struct mtk_freq_qos_data {
    struct freq_qos_request *req;
    struct hlist_node req_node;
    unsigned long addr;
    char caller_info1[KSYM_SYMBOL_LEN];
    char caller_info2[KSYM_SYMBOL_LEN];
    s32 min_value;
    s32 max_value;
    unsigned long last_update;
    unsigned int cpu;
};

struct mtk_freq_qos_req {
    struct mtk_freq_qos_data *last_min_req;
    struct mtk_freq_qos_data *min_dominant;
    struct mtk_freq_qos_data *last_max_req;
    struct mtk_freq_qos_data *max_dominant;
    s32 min_value;
    s32 max_value;
    struct notifier_block nb_min;
    struct notifier_block nb_max;
    unsigned int policy_idx;
};

struct control_mapping {
    int master;
    int policy_idx;
};

void mtk_freq_qos_add_request(void *data, struct freq_constraints *qos,
    struct freq_qos_request * req, enum freq_qos_req_type type,
    int value, int ret);
void mtk_freq_qos_update_request(void *data, struct freq_qos_request *req, int value);
void mtk_freq_qos_remove_request(void *data, struct freq_qos_request *req);
void dump_list(void);
int mtk_freq_qos_init(void);

#define FREQ_QOS_HT_SHIFT_BIT    6 /* 64 */
#define FREQ_QOS_HT_SZ           BIT(FREQ_QOS_HT_SHIFT_BIT)
