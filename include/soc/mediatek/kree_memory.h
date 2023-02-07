// SPDX-License-Identifier: GPL-2.0
/*
 * MediaTek MTEE definations
 *
 * Copyright (C) 2022 MediaTek Inc.
 */

#ifndef MTK_KREE_MEMORY_H
#define MTK_KREE_MEMORY_H

#define TZ_TA_MEM_UUID   "4477588a-8476-11e2-ad15-e41f1390d676"

/* Secure chunk memory handle define */
typedef uint32_t KREE_SECURECM_HANDLE;

/**
 * secure (chunk) memory type
 *
 * enum kree_mem_type: define the enum types for secure memory.
 *
 * @KREE_MEM_SEC_MEM: static secure memory carved out from trustzone, and compatible with original use.
 * @KREE_MEM_SEC_CM_TZ: static chunk memory carved out from trustzone, and compatible with original use.
 * @KREE_MEM_SEC_CM_CMA: dynamic chunk memory carved out from CMA.
 */
enum kree_mem_type {
	KREE_MEM_SEC_MEM,
	KREE_MEM_SEC_CM_TZ,
	KREE_MEM_SEC_CM_CMA
};

/* Command for Secure Memory Management */
#define TZCMD_MEM_SHAREDMEM_REG       0
#define TZCMD_MEM_SHAREDMEM_UNREG     1
#define TZCMD_MEM_SECUREMEM_ALLOC     2
#define TZCMD_MEM_SECUREMEM_REF       3
#define TZCMD_MEM_SECUREMEM_UNREF     4
#define TZCMD_MEM_SECURECM_ALLOC      5
#define TZCMD_MEM_SECURECM_REF        6
#define TZCMD_MEM_SECURECM_UNREF      7
#define TZCMD_MEM_SECURECM_RELEASE    8
#define TZCMD_MEM_SECURECM_APPEND     9
#define TZCMD_MEM_SECURECM_READ      10
#define TZCMD_MEM_SECURECM_WRITE     11
#define TZCMD_MEM_SECURECM_RSIZE     12
#define TZCMD_MEM_TOTAL_SIZE         13
#define TZCMD_MEM_SECUREMEM_ZALLOC   14
#define TZCMD_MEM_SECURECM_ZALLOC    15
#define TZCMD_MEM_RELEASE_SECURECM   16
#define TZCMD_MEM_SECUREMEM_ALLOC_WITH_TAG    17
#define TZCMD_MEM_SECURECM_ALLOC_WITH_TAG     18
#define TZCMD_MEM_SECUREMEM_ZALLOC_WITH_TAG   19
#define TZCMD_MEM_SECURECM_ZALLOC_WITH_TAG    20
#define TZCMD_MEM_SHAREDMEM_REG_WITH_TAG      21
#define TZCMD_MEM_USAGE_SECURECM              22

#endif

