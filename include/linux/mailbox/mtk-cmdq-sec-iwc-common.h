/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __CMDQ_SEC_IWC_COMMON_H__
#define __CMDQ_SEC_IWC_COMMON_H__

/*
 * shared DRAM
 * bit x = 1 means thread x raise IRQ
 */
#define CMDQ_SEC_SHARED_IRQ_RAISED_OFFSET	0
#define CMDQ_SEC_SHARED_THR_CNT_OFFSET		0x100
#define CMDQ_SEC_SHARED_TASK_VA_OFFSET		0x200
#define CMDQ_SEC_SHARED_OP_OFFSET		0x300
#define CMDQ_SEC_SHARED_SUSPEND_CNT		0x304
#define CMDQ_SEC_SHARED_RESET_CNT		0x308

/* commanad buffer & metadata */
#define CMDQ_TZ_CMD_BLOCK_SIZE		(20 << 12) /* MDP readback may request 20 pages */
#define CMDQ_IWC_MAX_CMD_LENGTH		(CMDQ_TZ_CMD_BLOCK_SIZE / 4)

#define CMDQ_IWC_MAX_ADDR_LIST_LENGTH	(30)

#define CMDQ_IWC_CLIENT_NAME		(16)

#define CMDQ_SEC_MESSAGE_INST_LEN	(8)
#define CMDQ_SEC_DISPATCH_LEN		(8)
#define CMDQ_MAX_READBACK_ENG		(8)

/*
 * Command IDs for normal world(TLC or linux kernel) to secure world
 */
/* submit current task */
#define CMD_CMDQ_IWC_SUBMIT_TASK	(1)
/* (not used)release resource in secure path per session */
#define CMD_CMDQ_IWC_RES_RELEASE	(2)
/* cancel current task */
#define CMD_CMDQ_IWC_CANCEL_TASK	(3)
/* create global resource for secure path */
#define CMD_CMDQ_IWC_PATH_RES_ALLOCATE	(4)
/* destroy globacl resource for secure path */
#define CMD_CMDQ_IWC_PATH_RES_RELEASE	(5)

/*
 * ERROR code number (ERRNO)
 * note the error result returns negative value, i.e, -(ERRNO)
 */
#define CMDQ_ERR_NOMEM					(12) /* out of memory */
#define CMDQ_ERR_FAULT					(14) /* bad address */

#define CMDQ_ERR_ADDR_CONVERT_HANDLE_2_PA		(1000)
#define CMDQ_ERR_ADDR_CONVERT_ALLOC_MVA			(1100)
#define CMDQ_ERR_ADDR_CONVERT_ALLOC_MVA_N2S		(1101)
#define CMDQ_ERR_ADDR_CONVERT_FREE_MVA			(1200)
#define CMDQ_ERR_PORT_CONFIG				(1300)

/* param check */
#define CMDQ_ERR_UNKNOWN_ADDR_METADATA_TYPE		(1400)
#define CMDQ_ERR_TOO_MANY_SEC_HANDLE			(1401)
/* security check */
#define CMDQ_ERR_SECURITY_INVALID_INSTR			(1500)
#define CMDQ_ERR_SECURITY_INVALID_SEC_HANDLE		(1501)
#define CMDQ_ERR_SECURITY_INVALID_DAPC_FALG		(1502)
#define CMDQ_ERR_INSERT_DAPC_INSTR_FAILED		(1503)
#define CMDQ_ERR_INSERT_PORT_SECURITY_INSTR_FAILED	(1504)
#define CMDQ_ERR_INVALID_SECURITY_THREAD		(1505)
#define CMDQ_ERR_PATH_RESOURCE_NOT_READY		(1506)
#define CMDQ_ERR_NULL_TASK				(1507)
#define CMDQ_ERR_SECURITY_INVALID_SOP			(1508)
#define CMDQ_ERR_SECURITY_INVALID_SEC_PORT_FALG		(1511)

enum cmdq_iwc_addr_metadata_type {
	CMDQ_IWC_H_2_PA		= 0, /* sec handle to sec PA */
	CMDQ_IWC_H_2_MVA	= 1, /* sec handle to sec MVA */
	CMDQ_IWC_NMVA_2_MVA	= 2, /* map normal MVA to secure world */
	CMDQ_IWC_PH_2_MVA	= 3, /* protected handle to sec MVA */
};

enum cmdq_sec_engine_enum {
	/* MDP */
	CMDQ_SEC_MDP_RDMA0		= 0,
	CMDQ_SEC_MDP_RDMA1		= 1,
	CMDQ_SEC_MDP_WDMA		= 2,
	CMDQ_SEC_MDP_RDMA2		= 3,
	CMDQ_SEC_MDP_RDMA3		= 4,
	CMDQ_SEC_MDP_WROT0		= 5,
	CMDQ_SEC_MDP_WROT1		= 6,
	CMDQ_SEC_MDP_WROT2		= 7,
	CMDQ_SEC_MDP_WROT3		= 8,
	CMDQ_SEC_MDP_HDR0		= 9,
	CMDQ_SEC_MDP_HDR1		= 10,
	CMDQ_SEC_MDP_HDR2		= 11,
	CMDQ_SEC_MDP_HDR3		= 12,
	CMDQ_SEC_MDP_AAL0		= 13,
	CMDQ_SEC_MDP_AAL1		= 14,
	CMDQ_SEC_MDP_AAL2		= 15,
	CMDQ_SEC_MDP_AAL3		= 16,

	/* DISP (VDOSYS0) */
	CMDQ_SEC_DISP_RDMA0		= 17,
	CMDQ_SEC_DISP_RDMA1		= 18,
	CMDQ_SEC_DISP_WDMA0		= 19,
	CMDQ_SEC_DISP_WDMA1		= 20,
	CMDQ_SEC_DISP_OVL0		= 21,
	CMDQ_SEC_DISP_OVL1		= 22,
	CMDQ_SEC_DISP_OVL2		= 23,
	CMDQ_SEC_DISP_2L_OVL0		= 24,
	CMDQ_SEC_DISP_2L_OVL1		= 25,
	CMDQ_SEC_DISP_2L_OVL2		= 26,

	/* DSIP (VDOSYS1) */
	CMDQ_SEC_VDO1_DISP_RDMA_L0	= 27,
	CMDQ_SEC_VDO1_DISP_RDMA_L1	= 28,
	CMDQ_SEC_VDO1_DISP_RDMA_L2	= 29,
	CMDQ_SEC_VDO1_DISP_RDMA_L3	= 30,

	/* VENC */
	CMDQ_SEC_VENC_BSDMA		= 31,
	CMDQ_SEC_VENC_CUR_LUMA		= 32,
	CMDQ_SEC_VENC_CUR_CHROMA	= 33,
	CMDQ_SEC_VENC_REF_LUMA		= 34,
	CMDQ_SEC_VENC_REF_CHROMA	= 35,
	CMDQ_SEC_VENC_REC		= 36,
	CMDQ_SEC_VENC_SUB_R_LUMA	= 37,
	CMDQ_SEC_VENC_SUB_W_LUMA	= 38,
	CMDQ_SEC_VENC_SV_COMV		= 39,
	CMDQ_SEC_VENC_RD_COMV		= 40,
	CMDQ_SEC_VENC_NBM_RDMA		= 41,
	CMDQ_SEC_VENC_NBM_WDMA		= 42,
	CMDQ_SEC_VENC_NBM_RDMA_LITE	= 43,
	CMDQ_SEC_VENC_NBM_WDMA_LITE	= 44,
	CMDQ_SEC_VENC_FCS_NBM_RDMA	= 45,
	CMDQ_SEC_VENC_FCS_NBM_WDMA	= 46,

	CMDQ_SEC_MAX_ENG_COUNT		/* keep in the end */
};

/*
 * IWC message
 */
struct iwcCmdqAddrMetadata_t {
	/*
	 * [IN] index of instruction
	 * Update its arg_b value to real PA/MVA in secure world
	 */
	u32 instrIndex;

	/*
	 * Note: Buffer and offset
	 *
	 *   -------------
	 *   |     |     |
	 *   -------------
	 *   ^     ^  ^  ^
	 *   A     B  C  D
	 *
	 *	A: baseHandle
	 *	B: baseHandle + blockOffset
	 *	C: baseHandle + blockOffset + offset
	 *	A~B or B~D: size
	 */

	u32 type;		/* [IN] addr handle type */
	u64 baseHandle;	/* [IN] secure address handle */
	u32 blockOffset;	/* [IN] block offset from handle(PA) to current block(plane) */
	u32 offset;	/* [IN]_b, buffser offset to secure handle */
	u32 size;		/* [IN] buffer size */
	u32 port;		/* [IN] HW port id (i.e. M4U port id)*/
};

struct iwcCmdqDebugConfig_t {
	s32 logLevel;
	s32 enableProfile;
};

struct iwcCmdqSecStatus_t {
	u32 step;
	s32 status;
	u32 args[4];
	u32 sec_inst[CMDQ_SEC_MESSAGE_INST_LEN];
	u32 inst_index;
	char dispatch[CMDQ_SEC_DISPATCH_LEN];
};

struct iwcCmdqMetadata_t {
	u32 addrListLength;
	struct iwcCmdqAddrMetadata_t addrList[CMDQ_IWC_MAX_ADDR_LIST_LENGTH];

	u64 enginesNeedDAPC;
	u64 enginesNeedPortSecurity;
};

struct iwcCmdqPathResource_t {
	long long shareMemoyPA; /* use long long for 64 bit compatible support */
	u32 size;
	bool useNormalIRQ; /* use normal IRQ in SWd */
};

struct iwcCmdqCancelTask_t {
	/* [IN] */
	s32 thread;
	u32 waitCookie;

	/* [OUT] */
	bool throwAEE;
	bool hasReset;
	s32 irqStatus; /* global secure IRQ flag */
	s32 irqFlag; /* thread IRQ flag */
	u32 errInstr[2]; /* errInstr[0] = instB, errInstr[1] = instA */
	u32 regValue;
	u32 pc;
};

struct iwcCmdqMetaBuf {
	u64 va;
	u64 size;
};

/* extension flag for secure driver, must sync with def */
enum sec_extension_iwc {
	IWC_MDP_AAL = 0,
	IWC_MDP_TDSHP,
};

struct readback_engine {
	u32 engine;
	u32 start;
	u32 count;
	u32 param;
};

struct iwcCmdqCommand_t {
	/* basic execution data */
	u32 thread;
	u32 scenario;
	u32 priority;
	u32 commandSize;
	u64 engineFlag;
	u32 pVABase[CMDQ_IWC_MAX_CMD_LENGTH];

	/* exec order data */
	u32 waitCookie; /* [IN] index in thread's task list, it should be (nextCookie - 1) */
	bool resetExecCnt;   /* [IN] reset HW thread */

	/* client info */
	s32 callerPid;
	char callerName[CMDQ_IWC_CLIENT_NAME];

	/* metadata */
	struct iwcCmdqMetadata_t metadata;

	/* client extension bits */
	u64 extension;
	u64 readback_pa;

	/* debug */
	u64 hNormalTask; /* handle to reference task in normal world */

	/* SVP HDR */
	u32 mdp_extension;
	struct readback_engine readback_engs[CMDQ_MAX_READBACK_ENG];
	u32 readback_cnt;
};

/*
 * Linex kernel and mobicore has their own MMU tables,
 * the latter's is used to map world shared memory and physical address
 * so mobicore dose not understand linux virtual address mapping.
 * If we want to transact a large buffer in TCI/DCI, there are 2 method (both need 1 copy):
 * 1. use mc_map, to map normal world buffer to WSM, and pass secure_virt_addr in TCI/DCI buffer
 *    note mc_map implies a memcopy to copy content from normal world to WSM.
 * 2. declare a fixed length array in TCI/DCI struct, and its size must be < 1M.
 */
struct iwcCmdqMessage_t {
	union {
		u32 cmd;	/* [IN] command id */
		s32 rsp;	/* [OUT] 0 for success, < 0 for error */
	};

	union {
		struct iwcCmdqCommand_t command;
		struct iwcCmdqCancelTask_t cancelTask;
		struct iwcCmdqPathResource_t pathResource;
	};

	struct iwcCmdqDebugConfig_t debug;
	struct iwcCmdqSecStatus_t secStatus;

	u8 cmdq_id;
};
#endif /* __CMDQ_SEC_IWC_COMMON_H__ */
