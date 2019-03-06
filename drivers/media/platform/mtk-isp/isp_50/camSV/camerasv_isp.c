/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

/******************************************************************************
 * camerasv_isp.c - Mediatek Linux ISP Device Driver
 *
 * DESCRIPTION:
 *     This file provid the other drivers ISP relative functions
 *
 ******************************************************************************/
#include <linux/types.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/proc_fs.h>  /* proc file use */
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/delay.h>
#include <linux/uaccess.h>
#include <linux/atomic.h>
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/vmalloc.h>
#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/printk.h> /*for kernel log reduction*/
#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-sg.h>
#include <media/videobuf2-vmalloc.h>
#include <linux/sched/clock.h> //cpu_clock()
#include <linux/ktime.h>

int camsv_debug;
EXPORT_SYMBOL_GPL(camsv_debug);
module_param_named(debug, camsv_debug, int, 0644);

#define dprintk(level, fmt, arg...)					      \
	do {								      \
		if (camsv_debug >= level)					      \
			pr_info("camsv: %s: " fmt, __func__, ## arg); \
	} while (0)

//for compatible cam modules
#define CAMSV_V4L2

#ifdef CONFIG_COMPAT
/* 64 bit */
#include <linux/fs.h>
#include <linux/compat.h>
#endif

#ifdef CONFIG_PM_WAKELOCKS
#include <linux/pm_wakeup.h>
#else
#include <linux/wakelock.h>
#endif

#ifdef CONFIG_OF
#include <linux/of_platform.h>  /* for device tree */
#include <linux/of_irq.h>       /* for device tree */
#include <linux/of_address.h>   /* for device tree */
#endif

#include "inc/camerasv_isp.h"
#include "inc/cam_regs.h"

/*  */
#ifndef MTRUE
#define MTRUE               1
#endif
#ifndef MFALSE
#define MFALSE              0
#endif

#define ISP_DEV_NAME                "camerasv-isp"
#define SMI_LARB_MMU_CTL            (1)
/*#define ENABLE_WAITIRQ_LOG*/ /* wait irq debug logs */
/*#define ENABLE_STT_IRQ_LOG*/  /*show STT irq debug logs */

/* Queue timestamp for deque. Update when non-drop frame @SOF */
#define TIMESTAMP_QUEUE_EN          (0)
#if (TIMESTAMP_QUEUE_EN == 1)
#define TSTMP_SUBSAMPLE_INTPL		(1)
#else
#define TSTMP_SUBSAMPLE_INTPL		(0)
#endif
#define ISP_BOTTOMHALF_WORKQ		(0)

#if (ISP_BOTTOMHALF_WORKQ == 1)
#include <linux/workqueue.h>
#endif

static int ISP_WaitIrq(struct ISP_WAIT_IRQ_STRUCT *WaitIrq);

/* ---------------------------------------------------------------------------- */

#define MyTag "[ISP]"
#define IRQTag "KEEPER"

#define LOG_VRB(format, args...)    pr_debug(MyTag "[%s] " format, __func__, ##args)

#define ISP_DEBUG
#ifdef ISP_DEBUG
#define LOG_DBG(format, args...)    pr_info(MyTag "[%s] " format, __func__, ##args)
#else
#define LOG_DBG(format, args...)
#endif

#define LOG_INF(format, args...)       pr_info(MyTag "[%s] " format, __func__, ##args)
#define LOG_NOTICE(format, args...)    pr_notice(MyTag "[%s] " format, __func__, ##args)
#define LOG_WRN(format, args...)    pr_warn(MyTag "[%s] " format, __func__, ##args)
#define LOG_ERR(format, args...)    pr_err(MyTag "[%s] " format, __func__, ##args)


/*******************************************************************************
 *
 ********************************************************************************/
#define mt_reg_sync_writel(v, a) \
		do {	\
			__raw_writel((v), (void __force __iomem *)((a)));	\
			/* add memory barrier */ \
			mb();  \
		} while (0)

#define ISP_WR32(addr, data)    mt_reg_sync_writel(data, addr)  /* For 89     Only.*/   /* NEED_TUNING_BY_PROJECT */
#define ISP_RD32(addr)                  ioread32((void *)addr)

/*******************************************************************************
 *
 ********************************************************************************/
/* dynamic log level */
#define ISP_DBG_INT                 (0x00000001)
#define ISP_DBG_READ_REG            (0x00000004)
#define ISP_DBG_WRITE_REG           (0x00000008)
#define ISP_DBG_CLK                 (0x00000010)
#define ISP_DBG_TASKLET             (0x00000020)
#define ISP_DBG_SCHEDULE_WORK       (0x00000040)
#define ISP_DBG_BUF_WRITE           (0x00000080)
#define ISP_DBG_BUF_CTRL            (0x00000100)
#define ISP_DBG_REF_CNT_CTRL        (0x00000200)
#define ISP_DBG_INT_2               (0x00000400)
#define ISP_DBG_INT_3               (0x00000800)
#define ISP_DBG_HW_DON              (0x00001000)
#define ISP_DBG_ION_CTRL            (0x00002000)

/*******************************************************************************
 *
 ********************************************************************************/
static irqreturn_t ISP_CAMSV_Irq_CAMSV(enum ISP_CAMSV_IRQ_TYPE_ENUM irq_module,
	enum ISP_CAMSV_DEV_NODE_ENUM cam_idx, const char *str, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_0(int  Irq, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_1(int  Irq, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_2(int  Irq, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_3(int  Irq, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_4(int  Irq, void *DeviceId);
static irqreturn_t ISP_CAMSV_Irq_CAMSV_5(int  Irq, void *DeviceId);


typedef irqreturn_t (*IRQ_CB)(int, void *);

struct ISR_TABLE {
	IRQ_CB          isr_fp;
	unsigned int    int_number;
	char            device_name[16];
};

#ifndef CONFIG_OF
static const struct ISR_TABLE IRQ_CAMSV_CB_TBL[ISP_IRQ_TYPE_AMOUNT] = {
	{ISP_Irq_CAM_A,     CAM0_IRQ_BIT_ID,    "CAM_A"},
	{NULL,                            0,    "CAM_B"},
	{ISP_Irq_CAMSV_0,   CAM_SV0_IRQ_BIT_ID, "CAMSV_0"},
	{ISP_Irq_CAMSV_1,   CAM_SV1_IRQ_BIT_ID, "CAMSV_1"},
	{NULL,                               0,     "UNI"}
};

#else
/* int number is got from kernel api */

static const struct ISR_TABLE IRQ_CAMSV_CB_TBL[ISP_IRQ_TYPE_AMOUNT] = {
	{ISP_CAMSV_Irq_CAMSV_0,   0,  "camsv1"},
	{ISP_CAMSV_Irq_CAMSV_1,   0,  "camsv2"},
	{ISP_CAMSV_Irq_CAMSV_2,   0,  "camsv3"},
	{ISP_CAMSV_Irq_CAMSV_3,   0,  "camsv4"},
	{ISP_CAMSV_Irq_CAMSV_4,   0,  "camsv5"},
	{ISP_CAMSV_Irq_CAMSV_5,   0,  "camsv6"},
};

/*
 * Note!!! The order and member of .compatible must be the same with that in
 *  "ISP_DEV_NODE_ENUM" in camera_isp.h
 */
static const struct of_device_id isp_camsv_of_ids[] = {
	{ .compatible = "mediatek,mt8183-camsv", },
	{ .compatible = "mediatek,camsv1", },
	{ .compatible = "mediatek,camsv2", },
	{ .compatible = "mediatek,camsv3", },
	{ .compatible = "mediatek,camsv4", },
	{ .compatible = "mediatek,camsv5", },
	{ .compatible = "mediatek,camsv6", },
	{}
};

#endif
/* //////////////////////////////////////////////////////////////////////////////////////////// */
/*  */
typedef void (*tasklet_cb)(unsigned long);
struct Tasklet_table {
	tasklet_cb tkt_cb;
	struct tasklet_struct  *pIsp_tkt;
};

static struct tasklet_struct tkt[ISP_IRQ_TYPE_AMOUNT];

static void ISP_TaskletFunc_SV_0(unsigned long data);
static void ISP_TaskletFunc_SV_1(unsigned long data);
static void ISP_TaskletFunc_SV_2(unsigned long data);
static void ISP_TaskletFunc_SV_3(unsigned long data);
static void ISP_TaskletFunc_SV_4(unsigned long data);
static void ISP_TaskletFunc_SV_5(unsigned long data);
static long ISP_Buf_CTRL_FUNC_V4L2(unsigned long Param);
static MUINT32 DMAO_CAMSV_BusSizeCal(struct IspDMACfg dma_cfg);
static bool CAMSV_PIPE_CHECK_DMAO_STATUS(struct CAMSV_BUF_CTRL camsv_buf_ctl);
static bool CAMSV_PIPE_CHECK_TG_CHECK(struct CAMSV_BUF_CTRL camsv_buf_ctl, MUINT32 intErrStatus);
static bool CAMSV_PIPE_CHECK_ENQUE_CHECK(struct CAMSV_BUF_CTRL camsv_buf_ctl);
static bool CAMSV_BUF_CTRL_C_FSM_SetFSM(enum E_STATE state, bool lock, struct CAMSV_BUF_CTRL *camsv_buf_ctl);
static void BUF_CTRL_CAMSV_IMGO_FBC_STATUS(struct CAMSV_BUF_CTRL camsv_buf_ctl);
static enum E_STATE CAMSV_BUF_CTRL_C_FSM_GetFSM(struct CAMSV_BUF_CTRL camsv_buf_ctl);
static MUINT32 CAMSV_BUF_CTRL_estimateTimeout(struct CAMSV_BUF_CTRL camsv_buf_ctl, MUINT32 subSample);
static void camsv_vb2_return_all_buffers(struct camsv_Module *camsv_m,
					enum vb2_buffer_state state);

static struct Tasklet_table isp_tasklet[ISP_IRQ_TYPE_AMOUNT] = {
	{ISP_TaskletFunc_SV_0,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_0_ST]},
	{ISP_TaskletFunc_SV_1,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_1_ST]},
	{ISP_TaskletFunc_SV_2,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_2_ST]},
	{ISP_TaskletFunc_SV_3,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_3_ST]},
	{ISP_TaskletFunc_SV_4,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_4_ST]},
	{ISP_TaskletFunc_SV_5,  &tkt[ISP_IRQ_TYPE_INT_CAMSV_5_ST]},
};

#if (ISP_BOTTOMHALF_WORKQ == 1)
struct IspWorkqueTable {
	enum ISP_CAMSV_IRQ_TYPE_ENUM	module;
	struct work_struct  isp_bh_work;
};

static void ISP_BH_Workqueue(struct work_struct *pWork);

static struct IspWorkqueTable isp_workque[ISP_IRQ_TYPE_AMOUNT] = {
	{ISP_IRQ_TYPE_INT_CAM_A_ST},
	{ISP_IRQ_TYPE_INT_CAM_B_ST},
	{ISP_IRQ_TYPE_INT_CAM_C_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_0_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_1_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_2_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_3_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_4_ST},
	{ISP_IRQ_TYPE_INT_CAMSV_5_ST},
	{ISP_IRQ_TYPE_INT_UNI_A_ST}
};
#endif

#ifdef CONFIG_OF

#include <linux/clk.h>
struct ISP_CLK_STRUCT {
	struct clk *ISP_CAM_CAMSYS;
	struct clk *ISP_CAM_CAMTG;
	struct clk *ISP_CAM_CAMSV0;
	struct clk *ISP_CAM_CAMSV1;
	struct clk *ISP_CAM_CAMSV2;

	struct device	*larbipu;
	struct device	*larbcam;
	struct device	*dev;
};

static struct ISP_CLK_STRUCT isp_clk;
static struct isp_device *isp_devs;
static int nr_isp_devs;
static unsigned int m_CurrentPPB;

#ifdef CONFIG_PM_WAKELOCKS
static struct wakeup_source isp_wake_lock;
#else
static struct wake_lock isp_wake_lock;
#endif
static int g_WaitLockCt;
static int g_CamSVUserCt;

/* Get HW modules' base address from device nodes */
#define ISP_CAMSYS_CONFIG_BASE          (isp_devs[ISP_CAMSYS_CONFIG_IDX].regs)
#define ISP_CAM_A_BASE                  (isp_devs[ISP_CAM_A_IDX].regs)
#define ISP_CAM_B_BASE                  (isp_devs[ISP_CAM_B_IDX].regs)
#define ISP_CAM_C_BASE                  (isp_devs[ISP_CAM_C_IDX].regs)
#define ISP_CAMSV0_BASE                 (isp_devs[ISP_CAMSV0_IDX].regs)
#define ISP_CAMSV1_BASE                 (isp_devs[ISP_CAMSV1_IDX].regs)
#define ISP_CAMSV2_BASE                 (isp_devs[ISP_CAMSV2_IDX].regs)
#define ISP_CAMSV3_BASE                 (isp_devs[ISP_CAMSV3_IDX].regs)
#define ISP_CAMSV4_BASE                 (isp_devs[ISP_CAMSV4_IDX].regs)
#define ISP_CAMSV5_BASE                 (isp_devs[ISP_CAMSV5_IDX].regs)
#define ISP_CAM_UNI_BASE                (isp_devs[ISP_UNI_A_IDX].regs)

#if (SMI_LARB_MMU_CTL == 1)
static void __iomem *SMI_LARB_BASE[8];
#endif

#endif

/* maximum number for supporting user to do interrupt operation */
/* index 0 is for all the user that do not do register irq first */
#define IRQ_USER_NUM_MAX 32
static  spinlock_t      SpinLock_UserKey;


#if (TIMESTAMP_QUEUE_EN == 1)
static int32_t ISP_PopBufTimestamp(unsigned int module, unsigned int dma_id, struct S_START_T *pTstp);
static int32_t ISP_WaitTimestampReady(unsigned int module, unsigned int dma_id);
#endif

/*******************************************************************************
 *
 ********************************************************************************/
/* internal data */
/* pointer to the kmalloc'd area, rounded up to a page boundary */
static int *pTbl_RTBuf[ISP_IRQ_TYPE_AMOUNT];
static int Tbl_RTBuf_MMPSize[ISP_IRQ_TYPE_AMOUNT];

/* original pointer for kmalloc'd area as returned by kmalloc */
static void *pBuf_kmalloc[ISP_IRQ_TYPE_AMOUNT];
/*  */
static struct ISP_RT_BUF_STRUCT *pstRTBuf[ISP_IRQ_TYPE_AMOUNT] = {NULL};

static unsigned int G_u4EnableClockCount;
static atomic_t G_u4DevNodeCt;

static int pr_detect_count;


/* isr dbg log , sw isr response counter , +1 when sw receive 1 sof isr. */
static unsigned int sof_count[ISP_IRQ_TYPE_AMOUNT] = {0};

/* current invoked time is at 1st sof or not during each streaming, reset when streaming off */
static bool g1stSof[ISP_IRQ_TYPE_AMOUNT] = {0};
#if (TSTMP_SUBSAMPLE_INTPL == 1)
static bool g1stSwP1Done[ISP_IRQ_TYPE_AMOUNT] = {0};
static unsigned long long gPrevSofTimestp[ISP_IRQ_TYPE_AMOUNT];
#endif

static struct S_START_T gSTime[ISP_IRQ_TYPE_AMOUNT] = {{0} };

#ifdef _MAGIC_NUM_ERR_HANDLING_
#define _INVALID_FRM_CNT_ 0xFFFF
#endif

/*save ion fd*/
//#define ENABLE_KEEP_ION_HANDLE

#ifdef ENABLE_KEEP_ION_HANDLE
#define _ion_keep_max_   (64)/*32*/
#include "inc/ion_drv.h" /*g_ion_device*/
static struct ion_client *pIon_client;
static struct mutex ion_client_mutex;
static int G_WRDMA_IonCt[ISP_CAMSV0_IDX - ISP_CAM_A_IDX][_dma_max_wr_*_ion_keep_max_];
static int G_WRDMA_IonFd[ISP_CAMSV0_IDX - ISP_CAM_A_IDX][_dma_max_wr_*_ion_keep_max_];
static struct ion_handle *G_WRDMA_IonHnd[ISP_CAMSV0_IDX - ISP_CAM_A_IDX][_dma_max_wr_*_ion_keep_max_];
/* protect G_WRDMA_IonHnd & G_WRDMA_IonFd */
static spinlock_t SpinLock_IonHnd[ISP_CAMSV0_IDX - ISP_CAM_A_IDX][_dma_max_wr_];

struct T_ION_TBL {
	enum ISP_CAMSV_DEV_NODE_ENUM node;
	int *pIonCt;
	int *pIonFd;
	struct ion_handle **pIonHnd;
	spinlock_t *pLock;
};

static struct T_ION_TBL gION_TBL[ISP_DEV_NODE_NUM] = {
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_CAM_A_IDX, (int *)G_WRDMA_IonCt[ISP_CAM_A_IDX - ISP_CAM_A_IDX],
		(int *)G_WRDMA_IonFd[ISP_CAM_A_IDX - ISP_CAM_A_IDX],
		(struct ion_handle **)G_WRDMA_IonHnd[ISP_CAM_A_IDX - ISP_CAM_A_IDX],
		(spinlock_t *)SpinLock_IonHnd[ISP_CAM_A_IDX - ISP_CAM_A_IDX]},
	{ISP_CAM_B_IDX, (int *)G_WRDMA_IonCt[ISP_CAM_B_IDX - ISP_CAM_A_IDX],
		(int *)G_WRDMA_IonFd[ISP_CAM_B_IDX - ISP_CAM_A_IDX],
		(struct ion_handle **)G_WRDMA_IonHnd[ISP_CAM_B_IDX - ISP_CAM_A_IDX],
		(spinlock_t *)SpinLock_IonHnd[ISP_CAM_B_IDX - ISP_CAM_A_IDX]},
	{ISP_CAM_C_IDX, (int *)G_WRDMA_IonCt[ISP_CAM_C_IDX - ISP_CAM_A_IDX],
		(int *)G_WRDMA_IonFd[ISP_CAM_C_IDX - ISP_CAM_A_IDX],
		(struct ion_handle **)G_WRDMA_IonHnd[ISP_CAM_C_IDX - ISP_CAM_A_IDX],
		(spinlock_t *)SpinLock_IonHnd[ISP_CAM_C_IDX - ISP_CAM_A_IDX]},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL},
	{ISP_DEV_NODE_NUM, NULL, NULL, NULL, NULL}
};
#endif
/*******************************************************************************
 *
 ********************************************************************************/
#define ISP_BUF_SIZE            (4096)
#define ISP_BUF_WRITE_AMOUNT    6

enum ISP_BUF_STATUS_ENUM {
	ISP_BUF_STATUS_EMPTY,
	ISP_BUF_STATUS_HOLD,
	ISP_BUF_STATUS_READY
};

struct ISP_BUF_STRUCT {
	enum ISP_BUF_STATUS_ENUM Status;
	unsigned int                Size;
	unsigned char *pData;
};

struct ISP_BUF_INFO_STRUCT {
	struct ISP_BUF_STRUCT      Read;
	struct ISP_BUF_STRUCT      Write[ISP_BUF_WRITE_AMOUNT];
};

enum ISP_HW_MODULE {
	CAM_A   = 0,
	CAM_B,
	/* CAM_C,        //not supported in everest */
	/* CAM_D,        //not supported in everest */
	CAM_MAX,
	CAMSV_START = CAM_MAX,
	CAMSV_0 = CAMSV_START,
	CAMSV_1,
	CAMSV_2,
	CAMSV_3,
	CAMSV_4,
	CAMSV_5,
	CAMSV_MAX,
	DIP_START = CAMSV_MAX,
	DIP_A = DIP_START,
	/* DIP_B,            //not supported in everest */
	DIP_MAX,
	MAX_ISP_HW_MODULE = DIP_MAX
};

/*******************************************************************************
 *
 ********************************************************************************/
#define ISP_ISR_MAX_NUM 32
#define INT_ERR_WARN_TIMER_THREAS 1000
#define INT_ERR_WARN_MAX_TIME 1

struct ISP_IRQ_ERR_WAN_CNT_STRUCT {
	unsigned int m_err_int_cnt[ISP_IRQ_TYPE_AMOUNT][ISP_ISR_MAX_NUM]; /* cnt for each err int # */
	unsigned int m_warn_int_cnt[ISP_IRQ_TYPE_AMOUNT][ISP_ISR_MAX_NUM]; /* cnt for each warning int # */
	unsigned int m_err_int_mark[ISP_IRQ_TYPE_AMOUNT]; /* mark for err int, where its cnt > threshold */
	unsigned int m_warn_int_mark[ISP_IRQ_TYPE_AMOUNT]; /* mark for warn int, where its cnt > threshold */
	unsigned long m_int_usec[ISP_IRQ_TYPE_AMOUNT];
};

static int FirstUnusedIrqUserKey = 1;
#define USERKEY_STR_LEN 128

struct UserKeyInfo {
	char userName[USERKEY_STR_LEN]; /* name for the user that register a userKey */
	int userKey;    /* the user key for that user */
};
/* array for recording the user name for a specific user key */
static struct UserKeyInfo IrqUserKey_UserInfo[IRQ_USER_NUM_MAX];

struct ISP_IRQ_INFO_STRUCT {
	/* Add an extra index for status type in Everest -> signal or dma */
	unsigned int    Status[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT][IRQ_USER_NUM_MAX];
	unsigned int    Mask[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT];
	unsigned int    ErrMask[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT];
	unsigned int    WarnMask[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT];
	unsigned int    Warn2Mask[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT];
	/* flag for indicating that user do mark for a interrupt or not */
	unsigned int    MarkedFlag[ISP_IRQ_TYPE_AMOUNT][ISP_IRQ_ST_AMOUNT][IRQ_USER_NUM_MAX];
	/* time for marking a specific interrupt */
	unsigned int    MarkedTime_sec[ISP_IRQ_TYPE_AMOUNT][32][IRQ_USER_NUM_MAX];
	/* time for marking a specific interrupt */
	unsigned int    MarkedTime_usec[ISP_IRQ_TYPE_AMOUNT][32][IRQ_USER_NUM_MAX];
	/* number of a specific signal that passed by */
	int             PassedBySigCnt[ISP_IRQ_TYPE_AMOUNT][32][IRQ_USER_NUM_MAX];
	/* */
	unsigned int    LastestSigTime_sec[ISP_IRQ_TYPE_AMOUNT][32];
	/* latest time for each interrupt */
	unsigned int    LastestSigTime_usec[ISP_IRQ_TYPE_AMOUNT][32];
	/* latest time for each interrupt */
};

struct ISP_TIME_LOG_STRUCT {
	unsigned int     Vd;
	unsigned int     Expdone;
	unsigned int     WorkQueueVd;
	unsigned int     WorkQueueExpdone;
	unsigned int     TaskletVd;
	unsigned int     TaskletExpdone;
};

#if (TIMESTAMP_QUEUE_EN == 1)
#define ISP_TIMESTPQ_DEPTH      (256)
struct ISP_TIMESTPQ_INFO_STRUCT {
	struct {
		struct S_START_T   TimeQue[ISP_TIMESTPQ_DEPTH];
		unsigned int     WrIndex; /* increase when p1done or dmao done */
		unsigned int     RdIndex; /* increase when user deque */
		unsigned long long  TotalWrCnt;
		unsigned long long  TotalRdCnt;
		/* TSTP_V3 unsigned int	    PrevFbcDropCnt; */
		unsigned int     PrevFbcWCnt;
	} Dmao[_camsv_max_];
	unsigned int  DmaEnStatus[_camsv_max_];
};
#endif

/**********************************************************************/
#define my_get_pow_idx(value)      \
	({                                                          \
		int i = 0, cnt = 0;                                  \
		for (i = 0; i < 32; i++) {                            \
			if ((value>>i) & (0x00000001)) {   \
				break;                                      \
			} else {                                            \
				cnt++;  \
			}                                      \
		}                                                    \
		cnt;                                                \
	})

static struct ISP_RAW_INT_STATUS g_ISPIntStatus[ISP_IRQ_TYPE_AMOUNT];
static struct ISP_RAW_INT_STATUS g_ISPIntStatus_SMI[ISP_IRQ_TYPE_AMOUNT];

static unsigned int g_DmaErr_CAM[ISP_IRQ_TYPE_AMOUNT][_camsv_max_] = {{0} };

#define SUPPORT_MAX_IRQ 32
struct ISP_INFO_STRUCT {
	spinlock_t                      SpinLockIspRef;
	spinlock_t                      SpinLockIsp;
	spinlock_t                      SpinLockIrq[ISP_IRQ_TYPE_AMOUNT];
	spinlock_t                      SpinLockIrqCnt[ISP_IRQ_TYPE_AMOUNT];
	spinlock_t                      SpinLockRTBC;
	spinlock_t                      SpinLockClock;
	wait_queue_head_t               WaitQueueHead[ISP_IRQ_TYPE_AMOUNT];
	/* wait_queue_head_t*              WaitQHeadList; */
	wait_queue_head_t      WaitQHeadList[SUPPORT_MAX_IRQ];
	unsigned int                         UserCount;
	unsigned int                         DebugMask;
	int							IrqNum;
	struct ISP_IRQ_INFO_STRUCT			IrqInfo;
	struct ISP_IRQ_ERR_WAN_CNT_STRUCT		IrqCntInfo;
	struct ISP_BUF_INFO_STRUCT			BufInfo;
	struct ISP_TIME_LOG_STRUCT             TimeLog;
	#if (TIMESTAMP_QUEUE_EN == 1)
	struct ISP_TIMESTPQ_INFO_STRUCT        TstpQInfo[ISP_IRQ_TYPE_AMOUNT];
	#endif
};

static struct ISP_INFO_STRUCT IspInfo;
static bool    SuspnedRecord[ISP_DEV_NODE_NUM] = {0};

enum eLOG_TYPE {
	_LOG_DBG = 0,   /* currently, only used at ipl_buf_ctrl. to protect critical section */
	_LOG_INF = 1,
	_LOG_ERR = 2,
	_LOG_MAX = 3,
};

#define NORMAL_STR_LEN (512)
#define ERR_PAGE 2
#define DBG_PAGE 2
#define INF_PAGE 4
/* #define SV_LOG_STR_LEN NORMAL_STR_LEN */

#define LOG_PPNUM 2
struct SV_LOG_STR {
	unsigned int _cnt[LOG_PPNUM][_LOG_MAX];
	/* char   _str[_LOG_MAX][SV_LOG_STR_LEN]; */
	char *_str[LOG_PPNUM][_LOG_MAX];
	struct S_START_T   _lastIrqTime;
};

static void *pLog_kmalloc;
static struct SV_LOG_STR gSvLog[ISP_IRQ_TYPE_AMOUNT];

/**
 *   for irq used,keep log until IRQ_LOG_PRINTER being involked,
 *   limited:
 *   each log must shorter than 512 bytes
 *   total log length in each irq/logtype can't over 1024 bytes
 */
#define IRQ_LOG_KEEPER_T(sec, usec) {\
		ktime_t time;           \
		time = ktime_get();     \
		sec = time;        \
		do_div(sec, 1000);    \
		usec = do_div(sec, 1000000);\
	}

#define IRQ_LOG_KEEPER(irq, ppb, logT, fmt, ...) do {\
	char *ptr; \
	char *pDes;\
	int avaLen;\
	unsigned int *ptr2 = &gSvLog[irq]._cnt[ppb][logT];\
	unsigned int str_leng;\
	unsigned int i;\
	struct SV_LOG_STR *pSrc = &gSvLog[irq];\
	if (logT == _LOG_ERR) {\
		str_leng = NORMAL_STR_LEN*ERR_PAGE; \
	} else if (logT == _LOG_DBG) {\
		str_leng = NORMAL_STR_LEN*DBG_PAGE; \
	} else if (logT == _LOG_INF) {\
		str_leng = NORMAL_STR_LEN*INF_PAGE;\
	} else {\
		str_leng = 0;\
	} \
	ptr = pDes = (char *)&(gSvLog[irq]._str[ppb][logT][gSvLog[irq]._cnt[ppb][logT]]);    \
	avaLen = str_leng - 1 - gSvLog[irq]._cnt[ppb][logT];\
	if (avaLen > 1) {\
		snprintf((char *)(pDes), avaLen, "[%d.%06d]" fmt,\
			gSvLog[irq]._lastIrqTime.sec, gSvLog[irq]._lastIrqTime.usec,\
			##__VA_ARGS__);   \
		if ('\0' != gSvLog[irq]._str[ppb][logT][str_leng - 1]) {\
			LOG_NOTICE("log str over flow(%d)", irq);\
		} \
		while (*ptr++ != '\0') {        \
			(*ptr2)++;\
		}     \
	} else { \
		LOG_INF("(%d)(%d)log str avalible=0, print log\n", irq, logT);\
		ptr = pSrc->_str[ppb][logT];\
		if (pSrc->_cnt[ppb][logT] != 0) {\
			if (logT == _LOG_DBG) {\
				for (i = 0; i < DBG_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_DBG("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_DBG("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else if (logT == _LOG_INF) {\
				for (i = 0; i < INF_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_INF("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_INF("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else if (logT == _LOG_ERR) {\
				for (i = 0; i < ERR_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_NOTICE("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_NOTICE("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else {\
				LOG_NOTICE("N.S.%d", logT);\
			} \
			ptr[0] = '\0';\
			pSrc->_cnt[ppb][logT] = 0;\
			avaLen = str_leng - 1;\
			ptr = pDes = (char *)&(pSrc->_str[ppb][logT][pSrc->_cnt[ppb][logT]]);\
			ptr2 = &(pSrc->_cnt[ppb][logT]);\
			snprintf((char *)(pDes), avaLen, fmt, ##__VA_ARGS__);   \
			while (*ptr++ != '\0') {\
				(*ptr2)++;\
			} \
		} \
	} \
} while (0)

#define IRQ_LOG_PRINTER(irq, ppb_in, logT_in) do {\
		struct SV_LOG_STR *pSrc = &gSvLog[irq];\
		char *ptr;\
		unsigned int i;\
		int ppb = 0;\
		int logT = 0;\
		if (ppb_in > 1) {\
			ppb = 1;\
		} else{\
			ppb = ppb_in;\
		} \
		if (logT_in > _LOG_ERR) {\
			logT = _LOG_ERR;\
		} else{\
			logT = logT_in;\
		} \
		ptr = pSrc->_str[ppb][logT];\
		if (pSrc->_cnt[ppb][logT] != 0) {\
			if (logT == _LOG_DBG) {\
				for (i = 0; i < DBG_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_DBG("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_DBG("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else if (logT == _LOG_INF) {\
				for (i = 0; i < INF_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_INF("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_INF("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else if (logT == _LOG_ERR) {\
				for (i = 0; i < ERR_PAGE; i++) {\
					if (ptr[NORMAL_STR_LEN*(i+1) - 1] != '\0') {\
						ptr[NORMAL_STR_LEN*(i+1) - 1] = '\0';\
						LOG_NOTICE("%s", &ptr[NORMAL_STR_LEN*i]);\
					} else{\
						LOG_NOTICE("%s", &ptr[NORMAL_STR_LEN*i]);\
						break;\
					} \
				} \
			} \
			else {\
				LOG_NOTICE("N.S.%d", logT);\
			} \
			ptr[0] = '\0';\
			pSrc->_cnt[ppb][logT] = 0;\
		} \
	} while (0)

/* //////////////////////////////////////////////////// */

struct _isp_bk_reg_t {
	unsigned int  CAM_TG_INTER_ST;                                 /* 453C*/
};

static struct _isp_bk_reg_t g_BkReg[ISP_IRQ_TYPE_AMOUNT];

/* if isp has been suspend, frame cnt needs to add previous value*/
#define ISP_RD32_TG_CAM_FRM_CNT(IrqType, reg_module) ({\
	unsigned int _regVal;\
	_regVal = ISP_RD32(CAMSV_REG_TG_INTER_ST(reg_module));\
	_regVal = ((_regVal & 0x00FF0000) >> 16) + g_BkReg[IrqType].CAM_TG_INTER_ST;\
	if (_regVal > 255) { \
		_regVal -= 256;\
	} \
	_regVal;\
})

/*******************************************************************************
 *
 ********************************************************************************/
static inline unsigned int ISP_MsToJiffies(unsigned int Ms)
{
	return ((Ms * HZ + 512) >> 10);
}

/*******************************************************************************
 *
 ********************************************************************************/
static inline unsigned int ISP_UsToJiffies(unsigned int Us)
{
	return (((Us / 1000) * HZ + 512) >> 10);
}

/*******************************************************************************
 *
 ********************************************************************************/
static inline unsigned int
ISP_GetIRQState(unsigned int type, unsigned int stType, unsigned int userNumber, unsigned int stus)
{
	unsigned int ret;
	unsigned long flags; /* old: unsigned int flags;*//* FIX to avoid build warning */

	/*  */
	spin_lock_irqsave(&(IspInfo.SpinLockIrq[type]), flags);
	dprintk(3, "type %d, stType %d, userNumber %d, stus %x, wait stus %x\n",
		type, stType, userNumber, IspInfo.IrqInfo.Status[type][stType][userNumber],
		stus);
	ret = (IspInfo.IrqInfo.Status[type][stType][userNumber] & stus);
	spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[type]), flags);
	/*  */
	return ret;
}



/*******************************************************************************
 *
 ********************************************************************************/
static inline unsigned int ISP_JiffiesToMs(unsigned int Jiffies)
{
	return ((Jiffies * 1000) / HZ);
}

static inline int CamSv_Pwn_On(void)
{
	int ret;

	ret = pm_runtime_get_sync(isp_clk.dev);
	if (ret)
		LOG_ERR("pm_runtime_get_sync fail %d", ret);
	return ret;
}

static inline int CamSv_Pwn_Off(void)
{
	int ret;

	ret = pm_runtime_put_sync(isp_clk.dev);
	if (ret)
		LOG_ERR("pm_runtime_put_sync fail %d", ret);
	return ret;
}

static inline void Prepare_Enable_ccf_clock(void)
{
	int ret;
	/* must keep this clk open order: CG_SCP_SYS_DIS-> CG_DISP0_SMI_COMMON -> CG_SCP_SYS_ISP/CAM -> ISP clk */

	LOG_INF("enable CG/MTCMOS through SMI CLK API\n");

	ret = pm_runtime_get_sync(isp_clk.larbipu);
	if (ret < 0)
		LOG_ERR("pm_runtime_get_sync larb3 fail %d", ret);

	ret = pm_runtime_get_sync(isp_clk.larbcam);
	if (ret < 0)
		LOG_ERR("pm_runtime_get_sync larb6 fail %d", ret);

	ret = clk_prepare_enable(isp_clk.ISP_CAM_CAMSYS);
	if (ret)
		LOG_NOTICE("cannot pre-en ISP_CAM_CAMSYS clock\n");

	ret = clk_prepare_enable(isp_clk.ISP_CAM_CAMTG);
	if (ret)
		LOG_NOTICE("cannot pre-en ISP_CAM_CAMTG clock\n");

	ret = clk_prepare_enable(isp_clk.ISP_CAM_CAMSV0);
	if (ret)
		LOG_NOTICE("cannot pre-en ISP_CAM_CAMSV0 clock\n");

	ret = clk_prepare_enable(isp_clk.ISP_CAM_CAMSV1);
	if (ret)
		LOG_NOTICE("cannot pre-en ISP_CAM_CAMSV1 clock\n");

	ret = clk_prepare_enable(isp_clk.ISP_CAM_CAMSV2);
	if (ret)
		LOG_NOTICE("cannot pre-en ISP_CAM_CAMSV2 clock\n");

}

static inline void Disable_Unprepare_ccf_clock(void)
{
	/* must keep this clk close order: ISP clk -> CG_SCP_SYS_ISP/CAM -> CG_DISP0_SMI_COMMON -> CG_SCP_SYS_DIS */
	clk_disable_unprepare(isp_clk.ISP_CAM_CAMSV0);
	clk_disable_unprepare(isp_clk.ISP_CAM_CAMSV1);
	clk_disable_unprepare(isp_clk.ISP_CAM_CAMSV2);
	clk_disable_unprepare(isp_clk.ISP_CAM_CAMTG);
	clk_disable_unprepare(isp_clk.ISP_CAM_CAMSYS);

	pm_runtime_put_sync(isp_clk.larbcam);
	pm_runtime_put_sync(isp_clk.larbipu);

	LOG_INF("disable CG/MTCMOS through SMI CLK API\n");
}

/*******************************************************************************
 *	V4L2 CamSV ioctrl
 ********************************************************************************/

int camsv_VF_GET_IRQ_MODULE(enum ISP_CAMSV_DEV_NODE_ENUM cam_idx)
{
	enum ISP_CAMSV_IRQ_TYPE_ENUM m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_0_ST;

	switch (cam_idx) {
		/* CAMSV */
		case ISP_CAMSV0_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_0_ST;
			break;
		}
		case ISP_CAMSV1_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_1_ST;
			break;
		}
		case ISP_CAMSV2_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_2_ST;
			break;
		}
		case ISP_CAMSV3_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_3_ST;
			break;
		}
		case ISP_CAMSV4_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_4_ST;
			break;
		}
		case ISP_CAMSV5_IDX: {
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_5_ST;
			break;
		}
		default: {
			dprintk(1, "cam_idx %d unsupport(camsv only)\n", cam_idx);
			m_isp_irq_module = ISP_IRQ_TYPE_INT_CAMSV_0_ST;
			break;
		}
	}

	return m_isp_irq_module;
}

int camsv_VF_WAIT_IRQ(struct camsv_Module *camsv_m, struct ISP_WAIT_IRQ_ST *IrqInfo)
{
	struct ISP_WAIT_IRQ_STRUCT irqstruct;
	struct timeval time_frmb;
	struct timeval Snd_time_frmb;
	unsigned long long  sec = 0;
	unsigned long       usec = 0;
	unsigned long long  Sndsec = 0;
	unsigned long       Sndusec = 0;
	int Ret = 0;
	MUINT32 OrgTimeOut;
	enum ISP_IRQ_CLEAR_ENUM OrgClr;

	dprintk(3, "camsv_m->camsv_port_input.u4HwModule %d\n",
		camsv_m->camsv_port_input.u4HwModule);

	OrgTimeOut = IrqInfo->Timeout;
	OrgClr = IrqInfo->Clear;
	irqstruct.Type = camsv_VF_GET_IRQ_MODULE(camsv_m->camsv_port_input.u4HwModule);
	memcpy(&irqstruct.EventInfo, IrqInfo, sizeof(struct ISP_WAIT_IRQ_ST));

	do {

		/*  */
		sec = cpu_clock(0);     /* ns */
		do_div(sec, 1000);    /* usec */
		usec = do_div(sec, 1000000);    /* sec and usec */
		time_frmb.tv_usec = usec;
		time_frmb.tv_sec = sec;


		dprintk(4, "1 IRQ type(%d), timeout(%d), userkey(%d), st_status(%d), status(%x), t(%ld.%ld)\n",
			irqstruct.Type, irqstruct.EventInfo.Timeout,
			irqstruct.EventInfo.UserKey, irqstruct.EventInfo.St_type, irqstruct.EventInfo.Status,
			time_frmb.tv_sec, time_frmb.tv_usec);

		Ret = ISP_WaitIrq(&irqstruct);

		/*  */
		Sndsec = cpu_clock(0);     /* ns */
		do_div(Sndsec, 1000);    /* usec */
		Sndusec = do_div(Sndsec, 1000000);    /* sec and usec */
		Snd_time_frmb.tv_usec = Sndusec;
		Snd_time_frmb.tv_sec = Sndsec;

		dprintk(4, "2 IRQ type(%d), timeout(%d), userkey(%d), st_status(%d), status(%x), t(%ld.%ld), Ret %d\n",
			irqstruct.Type, irqstruct.EventInfo.Timeout,
			irqstruct.EventInfo.UserKey, irqstruct.EventInfo.St_type, irqstruct.EventInfo.Status,
			Snd_time_frmb.tv_sec, Snd_time_frmb.tv_usec, Ret);

		//receive restart system call signal, errno == SIG_ERESTARTSYS
		if ((Ret < 0) && (irqstruct.EventInfo.Timeout > 0)) {
			if ((Sndsec-sec) > 1000 && (((Sndsec-sec)/1000) < irqstruct.EventInfo.Timeout)) { //at least 1ms
				irqstruct.EventInfo.Timeout = irqstruct.EventInfo.Timeout - ((Sndsec-sec)/1000);
				irqstruct.EventInfo.Clear = ISP_IRQ_CLEAR_NONE;
				dprintk(1, "Interrupted by other wait again. Type(%d),Status(0x%08x),Timeout(%dms)\n",
					irqstruct.Type, IrqInfo->Status, irqstruct.EventInfo.Timeout);
			} else {
				break;
			}
		} else
			break;

	} while (1);

	if (Ret < 0) {
		dprintk(1, "ISP(0x%x)_WAIT_IRQ fail(%d). Wait Status(0x%08x), Timeout(%d).\n",
		irqstruct.Type, Ret, IrqInfo->Status, IrqInfo->Timeout);
		return MFALSE;
	}
	return MTRUE;
}

int camsv_VF_LOG(int module, int irq_type, int mode_value)
{
	unsigned int vf, cam_dmao = 0;

	vf = ISP_RD32(CAMSV_REG_TG_VF_CON(module));

	switch (mode_value) {
		/* CAMSV */
		case 11: {
			dprintk(3, "CAMSV_%d viewFinder is ON\n", (irq_type-3));
			cam_dmao = (ISP_RD32(CAMSV_REG_MODULE_EN(module)) & 0x10);
			dprintk(3, "CAMSV_%d:[DMA_EN]:0x%x\n", (irq_type-3), cam_dmao);
			vf = ISP_RD32(CAMSV_REG_TG_VF_CON(module));
			dprintk(3, "is ON %x\n", ISP_RD32(CAMSV_REG_TG_VF_CON(module)));
			if (vf & 0x1)
				LOG_NOTICE("CAMSV_%d: vf already enabled\n", (irq_type-3));
			else
				ISP_WR32(CAMSV_REG_TG_VF_CON(module), (vf+0x1));

			pstRTBuf[irq_type]->ring_buf[_camsv_imgo_].active =
				((cam_dmao & 0x10) ? (MTRUE) : (MFALSE));
			/*reset 1st sof flag when vf is enabled*/
			g1stSof[irq_type] = MTRUE;
			break;
		}
		case 10: {
			dprintk(3, "CAMSV_%d viewFinder is OFF\n", (irq_type-3));
			vf = ISP_RD32(CAMSV_REG_TG_VF_CON(module));
			dprintk(3, "is OFF %x\n", ISP_RD32(CAMSV_REG_TG_VF_CON(module)));
			if (vf & 0x1)
				ISP_WR32(CAMSV_REG_TG_VF_CON(module), (vf-0x1));
			else
				LOG_NOTICE("CAMSV_%d: vf already disalbed\n", (irq_type-3));
			break;
		}
		default: {
			dprintk(1, "mode_value %d unsupport\n", mode_value);
		}
	}
	return 0;
}

/*******************************************************************************
 *	V4L2 CamSV configs
 ********************************************************************************/
int CAMSV_TG_CTRL_config(struct CAMSV_TG_CTRL camsv_tg_cfg)
{
	unsigned int reg_module = camsv_tg_cfg.m_hwModule;
	unsigned int m_SubSample = camsv_tg_cfg.m_SubSample;
	unsigned int m_continuous = camsv_tg_cfg.m_continuous;
	enum E_CamPixelMode m_PixMode = camsv_tg_cfg.m_PixMode;
	struct IspRect *m_Crop = &(camsv_tg_cfg.m_Crop);
	unsigned int regVal;

	dprintk(3, " + reg_module %d\n", reg_module);
	//subsample
	//for vsync subsample function, need to make sure cmos_en is off.
	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), 0xFFFFFFFE&regVal); /*[0], CMOS_EN=0*/
	dprintk(3, " m_SubSample(%d)\n", m_SubSample);
	if (m_SubSample) {
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
		//sof
		regVal |= 0x00040000;/*[18], SOF_SUB_EN=1*/
		//vsync
		regVal |= 0x00020000;/*[17], VS_SUB_EN=1*/
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), regVal);
		ISP_WR32(CAMSV_REG_TG_SUB_PERIOD(reg_module), ((m_SubSample<<8)|m_SubSample));
	} else{
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
		//sof
		regVal &= 0xFFFBFFFF;/*[18], SOF_SUB_EN=0*/
		//vsync
		regVal &= 0xFFFDFFFF;/*[17], VS_SUB_EN=0*/
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), regVal);
		ISP_WR32(CAMSV_REG_TG_SUB_PERIOD(reg_module), ((m_SubSample<<8)|m_SubSample));
	}

	//timestamp
	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), (0x00010000|regVal)); /*[16], TIME_STP_EN=1*/

	//trig mode
	dprintk(3, "m_continuous(%d)\n", m_continuous);
	if (m_continuous) {
		regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(reg_module));
		ISP_WR32(CAMSV_REG_TG_VF_CON(reg_module), (0xFFFFFFFD&regVal)); /*[1], SINGLE_MODE=0*/
	} else{
		regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(reg_module));
		ISP_WR32(CAMSV_REG_TG_VF_CON(reg_module), (0x00000002|regVal)); /*[1], SINGLE_MODE=1*/
	}

	//pix mode
	dprintk(3, "m_PixMode(%x)\n", m_PixMode);
	switch (m_PixMode) {
	case ePixMode_1:
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
		/*[1], DBL_DATA_BUS=0, [13], DBL_DATA_BUS1=0*/
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), (0xFFFFDFFD&regVal));
		break;
	case ePixMode_2:
		regVal = (0x00000002 | ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module)));/*[1], DBL_DATA_BUS=1*/
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), (0xFFFFDFFF&regVal)); /*[13], DBL_DATA_BUS1=0*/
		break;
	case ePixMode_4:
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
		/*[1], DBL_DATA_BUS=1, [13], DBL_DATA_BUS1=1*/
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), (0x00002002|regVal));
		break;
	default:
		LOG_INF("- unsupported pix mode:0x%x\n", m_PixMode);
		break;
	}

	//cropping window
	dprintk(3, "m_Crop.w(%ld 0x%08lx)\n", m_Crop->w, m_Crop->w);
	if ((m_Crop->w % 4) != 0) {
		LOG_INF("TG cropping size need 4-alignment\n");
		return 1;
	}

	regVal = ISP_RD32(CAMSV_REG_TG_SEN_GRAB_PXL(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_GRAB_PXL(reg_module), (((m_Crop->w+m_Crop->x)<<16)|m_Crop->x));
	regVal = ISP_RD32(CAMSV_REG_TG_SEN_GRAB_LIN(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_GRAB_LIN(reg_module), (((m_Crop->h+m_Crop->y)<<16)|m_Crop->y));

	//
	dprintk(3, "CAMSV_TG_CTRL::_config-\n");

	return 0;
}

void CAMSV_TG_CTRL_enable(struct CAMSV_TG_CTRL camsv_tg_cfg)
{
	unsigned int reg_module = camsv_tg_cfg.m_hwModule;
	unsigned int regVal;

	dprintk(3, "CAMSV_TG_CTRL::_enable+\n");
	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), (0x00000001|regVal)); /*[0], CMOS_EN=1*/
}

void CAMSV_TG_CTRL_disable(struct CAMSV_TG_CTRL camsv_tg_cfg)
{
	unsigned int reg_module = camsv_tg_cfg.m_hwModule;
	unsigned int regVal;

	dprintk(3, "CAMSV_TG_CTRL::_disable+\n");
	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(reg_module));
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(reg_module), 0xFFFFFFFE&regVal); /*[0], CMOS_EN=0*/
}

int CAMSV_TOP_CTRL_config(struct CAMSV_TOP_CTRL camsv_top_cfg)
{
	unsigned int m_hwModule = camsv_top_cfg.m_hwModule;
	unsigned int m_SubSample = camsv_top_cfg.SubSample;
	enum E_CamPixelMode m_PixMode = camsv_top_cfg.m_PixMode;
	struct ISP_BUFFER_CTRL_STRUCT buf_ctrl;
		unsigned int _clrPort = 1;
		unsigned int _dma[1] = {_camsv_imgo_};
		unsigned int regVal;
		unsigned int i = 0;/*_loglevel = 0,*/
		unsigned int int_en = (SV_VS1_ST |
		SV_TG_ERR_ST |
		SV_TG_GBERR_ST |
		SV_SOF_INT_ST |
		SV_HW_PASS1_DON_ST |
		SV_HW_IMGO_ERR_ST |
		SV_HW_IMGO_OVERR_ST |
		SV_SW_PASS1_DON_ST);

	dprintk(3, " +\n");

	buf_ctrl.module = (m_hwModule-2); /* transfer ISP_DEV_NODE_ENUM to ISP_IRQ_TYPE_ENUM */
	while (_clrPort--) {
		buf_ctrl.ctrl = ISP_RT_BUF_CTRL_CLEAR;
		buf_ctrl.buf_id = (enum _isp_dma_enum_)_dma[_clrPort];
		buf_ctrl.data_ptr = NULL;
		buf_ctrl.pExtend = 0;

			if (ISP_Buf_CTRL_FUNC_V4L2((unsigned long)&buf_ctrl))
				LOG_INF("ERROR:clear buf ctrl fail\n");
		}

	//reset
	dprintk(3, "CAMSV TOP reset\n");
	ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x4); /*SW_RST: 1*/
	ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); /*SW_RST: 0*/
	ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x1); /*IMGO_RST_TRIG: 1*/

	while ((ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)) != 0x3) && i++ < 1000) { // Polling IMGO_RST_ST to 1
		dprintk(3, "CAMSV resetting.. %d ..CAMSV_SW_CTL:0x%x\n", i, ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)));
	}
	ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); // IMGO_RST_TRIG: 0

	//func en
	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0x40000001|regVal); /*[0], TG_EN=1, [30], DB_EN=1*/

	//fmt sel
	dprintk(3, "FMT_SEL.Raw %x\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Raw);
	regVal = camsv_top_cfg.camsv_top_ctl.FMT_SEL.Raw;
	ISP_WR32(CAMSV_REG_FMT_SEL(m_hwModule), regVal);

	//interrupt en
	ISP_WR32(CAMSV_REG_INT_EN(m_hwModule), int_en);

	//subsample p1 done
	if (m_SubSample) {
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0x00000020|regVal); /*[5], DOWN_SAMPLE_EN=1*/
	} else {
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0xFFFFFFDF&regVal); /*[5], DOWN_SAMPLE_EN=0*/
	}
	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
	/*[8-13], DOWN_SAMPLE_PERIOD*/
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), ((0xFFFFC0FF)&regVal)|(m_SubSample<<8));

	// PAK setting
	switch (camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT) {
	case SV_TG_FMT_RAW8:
		dprintk(3, "TG1_FMT(%d) SV_TG_FMT_RAW8\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		regVal |= 0x00000004;
		regVal &= 0xFFFFFFF7;
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), regVal); /*[2], PAK_EN=1, [3], PAK_SEL=0*/
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), 0xFFFFFFF8&regVal); /*[0-2], PAK_MODE=0*/
		break;
	case SV_TG_FMT_RAW10:
		dprintk(3, "TG1_FMT(%d) SV_TG_FMT_RAW10\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		regVal |= 0x00000004;
		regVal &= 0xFFFFFFF7;
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), regVal); /*[2], PAK_EN=1, [3], PAK_SEL=0*/
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), ((0xFFFFFFF8)&regVal)|(0x00000001)); /*[0-2], PAK_MODE=1*/
		break;
	case SV_TG_FMT_RAW12:
		dprintk(3, "TG1_FMT(%d) SV_TG_FMT_RAW12\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		regVal |= 0x00000004;
		regVal &= 0xFFFFFFF7;
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), regVal); /*[2], PAK_EN=1, [3], PAK_SEL=0*/
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), ((0xFFFFFFF8)&regVal)|(0x00000002)); /*[0-2], PAK_MODE=2*/
		break;
	case SV_TG_FMT_RAW14:
		dprintk(3, "TG1_FMT(%d)\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		/* Fall through */
	case SV_TG_FMT_YUV422:
		dprintk(3, "TG1_FMT(%d)\n",  camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		/* Fall through */
	case SV_TG_FMT_JPG:
		dprintk(3, "TG1_FMT(%d)\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		regVal &= 0xFFFFFFFB;
		regVal |= 0x00000008;
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), regVal); /*[2], PAK_EN=0, [3], PAK_SEL=1*/
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), 0xFFFFFFF8&regVal); /*[0-2], PAK_MODE=0*/
		break;
	default:
		LOG_INF("Unsupported TG fmt:%d\n", camsv_top_cfg.camsv_top_ctl.FMT_SEL.Bits.TG1_FMT);
	}

	//pix mode
	switch (m_PixMode) {
	case ePixMode_1:
		dprintk(3, "pixmode(%d) _1_pix_\n", m_PixMode);
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), 0xFFFFFFCF&regVal); /*[4-5], PAK_DBL_MODE=0*/
		break;
	case ePixMode_2:
		dprintk(3, "pixmode(%d) _2_pix_\n", m_PixMode);
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), (0xFFFFFFCF&regVal)|(0x1<<4)); /*[4-5], PAK_DBL_MODE=1*/
		break;
	case ePixMode_4:
		dprintk(3, "pixmode(%d) _4_pix_\n", m_PixMode);
		regVal = ISP_RD32(CAMSV_REG_PAK(m_hwModule));
		ISP_WR32(CAMSV_REG_PAK(m_hwModule), (0xFFFFFFCF&regVal)|(0x2<<4)); /*[4-5], PAK_DBL_MODE=2*/
		break;
	default:
		LOG_INF("- unsupported pix mode:0x%x\n", m_PixMode);
		break;
	}

	//reset FH
	ISP_WR32(CAMSV_REG_DMA_FRAME_HEADER_EN(m_hwModule), 0x0);

	//special
	regVal = ISP_RD32(CAMSV_REG_DMA_RSV1(m_hwModule))&0x7fffffff;
	ISP_WR32(CAMSV_REG_DMA_RSV1(m_hwModule), regVal);
	ISP_WR32(CAMSV_REG_DMA_RSV6(m_hwModule), 0xffffffff);

	//dma performance
	regVal = ISP_RD32(CAMSV_REG_SPECIAL_FUN_EN(m_hwModule))|0x61000000;
	ISP_WR32(CAMSV_REG_SPECIAL_FUN_EN(m_hwModule), regVal);

	dprintk(3, "en(0x%08x),fmtSel(0x%08x),intEn(0x%08x),SubSample(0x%x)\n",
		ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule)),
		camsv_top_cfg.camsv_top_ctl.FMT_SEL.Raw,
		int_en, m_SubSample);

	dprintk(3, "CAMSV_TOP_CTRL::_config-\n");

	return 0;
}

int CAMSV_TOP_CTRL_enable(struct CAMSV_TOP_CTRL camsv_top_cfg)
{
	unsigned int m_hwModule = camsv_top_cfg.m_hwModule;
	unsigned int regVal;
	struct ISP_CLEAR_IRQ_ST clr_irq;
	struct ISP_CLEAR_IRQ_STRUCT    ClearIrq;
	bool m_bBusy = MFALSE;
	int i = 0;
	unsigned long flags = 0;
	unsigned int dbg[3] = {m_hwModule, ISP_IRQ_TYPE_INT_CAMSV_0_ST, 11};
	int ret = 0;

	dprintk(3, "CAMSV_TOP_CTRL::_enable+, m_hwModule %d\n", m_hwModule);

	clr_irq.Status = ClearIrq.EventInfo.Status = SW_PASS1_DON_ST;
	clr_irq.UserKey = ClearIrq.EventInfo.UserKey = 0x0;
	clr_irq.St_type = ClearIrq.EventInfo.St_type = SIGNAL_INT;
	ClearIrq.Type = ISP_IRQ_TYPE_INT_CAMSV_0_ST;

	// CAMSV clock enable
	regVal = ISP_RD32(CAMSV_REG_CLK_EN(m_hwModule));
	/*[0]TG_DP_CK_EN=1, [2]PAK_DP_CK_EN=1, [15]DMA_DP_CK_EN=1*/
	ISP_WR32(CAMSV_REG_CLK_EN(m_hwModule), regVal|0x00008005);

	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(m_hwModule));/*[0] CMOS_EN, check */

	if (regVal&0x1) {
		//ISP_CLEAR_IRQ
		i = ClearIrq.EventInfo.UserKey;/*avoid line over 120 char per line */
		dprintk(3, "ISP_CLEAR_IRQ:Type(%d),Status(0x%x), st_status(%d), IrqStatus(0x%x)\n",
			ClearIrq.Type, ClearIrq.EventInfo.Status, ClearIrq.EventInfo.St_type,
			IspInfo.IrqInfo.Status[ClearIrq.Type][ClearIrq.EventInfo.St_type][i]);
		spin_lock_irqsave(&(IspInfo.SpinLockIrq[ClearIrq.Type]), flags);
		IspInfo.IrqInfo.Status[ClearIrq.Type][ClearIrq.EventInfo.St_type][ClearIrq.EventInfo.UserKey] &=
			(~ClearIrq.EventInfo.Status);
		spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[ClearIrq.Type]), flags);

		dprintk(3, "IspInfo.IrqInfo.Status(%x),Type(%d),St_type(%d),UserKey(%d)\n",
			IspInfo.IrqInfo.Status[ClearIrq.Type][ClearIrq.EventInfo.St_type][ClearIrq.EventInfo.UserKey],
			ClearIrq.Type, ClearIrq.EventInfo.St_type,
			ClearIrq.EventInfo.UserKey);

		//ISP_VF_LOG
		ret = camsv_VF_LOG(dbg[0], dbg[1], dbg[2]);
		dprintk(3, "LOCK WAKE LOCK, ret %d, regVal %x\n", ret, regVal);
	} else {
		LOG_INF("cmos_en is still off,start fail, regVal %x\n", regVal);
		return -1;
	}

	m_bBusy = MTRUE;

	dprintk(3, "CAMSV_TOP_CTRL::_enable-\n");

	return 0;
}

int CAMSV_TOP_CTRL_disable(struct camsv_device *camsv, struct CAMSV_TOP_CTRL camsv_top_cfg)
{
	unsigned int m_hwModule = camsv_top_cfg.m_hwModule;
	unsigned int regVal;
	struct ISP_WAIT_IRQ_ST irq;
	bool ret;
	MUINT32 regstatus;
	unsigned int waitTgIdleCount = 10;
	MUINT32 _cnt = 0, i = 0;
	bool bForce = camsv_top_cfg.bForce;
	bool m_bBusy = MFALSE;
	struct ISP_BUFFER_CTRL_STRUCT buf_ctrl;
	MUINT32 _clrPort = 1;
	MUINT32 _dma[1] = {_camsv_imgo_};
	unsigned int dbg[3] = {m_hwModule, ISP_IRQ_TYPE_INT_CAMSV_0_ST, 10};
	int retv = 0;

	dprintk(3, "CAMSV_TOP_CTRL::_disable, u4HwModule %d, bForce %d +",
		camsv->camsv_module[camsv_top_cfg.m_hwModule-ISP_CAMSV0_IDX].camsv_port_input.u4HwModule, bForce);

	irq.Clear  = ISP_IRQ_CLEAR_WAIT;
	irq.Status = VS_INT_ST;
	irq.St_type = SIGNAL_INT;
	irq.Timeout = MIN_GRPFRM_TIME_MS * 2;
	irq.UserKey = 0x0;
	dbg[1] = camsv_VF_GET_IRQ_MODULE(
		camsv->camsv_module[camsv_top_cfg.m_hwModule-ISP_CAMSV0_IDX].camsv_port_input.u4HwModule);

	if (bForce == MFALSE) {
		regVal = 0x1&(ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule)));/*[0], VFDATA_EN*/
		if (regVal == 1) {
			//ISP_VF_LOG
			retv = camsv_VF_LOG(dbg[0], dbg[1], dbg[2]);
			do {
				++_cnt;
				ret = camsv_VF_WAIT_IRQ(&camsv->camsv_module[camsv_top_cfg.m_hwModule-ISP_CAMSV0_IDX],
					&irq);
				if (ret == MFALSE) {
					LOG_INF("wait Irq faile(%d)\n", _cnt);
					break;
				}
				dprintk(3, "wait vsync %d time for TG idle\n", _cnt);
				/*[8-13], TG_CAM_CS*/
				regVal = (0x00003F00&(ISP_RD32(CAMSV_REG_TG_INTER_ST(m_hwModule))))>>8;
				dprintk(3, "regstatus = 0x%08x", regstatus);
			} while (((0x00003F00&(ISP_RD32(CAMSV_REG_TG_INTER_ST(m_hwModule))))>>8) != 1 &&
			_cnt < waitTgIdleCount);
		} else {
			regVal = (0x00003F00&(ISP_RD32(CAMSV_REG_TG_INTER_ST(m_hwModule))))>>8;/*[8-13], TG_CAM_CS*/
			if (regVal == 1)
				LOG_INF("vf_en off + tg idle, no wait vsync\n");
		}
	} else {
		regVal = 0x1&(ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule)));/*[0], VFDATA_EN*/
		if (regVal) {
			//ISP_VF_LOG
			retv = camsv_VF_LOG(dbg[0], dbg[1], dbg[2]);
		}
		//reset first for forced stop
		dprintk(3, "CAMSV TOP reset\n");
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x4); /*SW_RST: 1*/
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); /*SW_RST: 0*/
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x1); /*IMGO_RST_TRIG: 1*/

		while ((ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)) != 0x3) && i++ < 1000) { // Polling IMGO_RST_ST to 1
			dprintk(3, "CAMSV resetting.. %d ..CAMSV_SW_CTL:0x%x\n", i,
				ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)));
		}
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); // IMGO_RST_TRIG: 0
	}

	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0xBFFFFFFF&regVal); /*[30], DB_EN=0 disable double buffer */
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0x0); //disable double buffer, TG_EN, DOWN_SAMPLE, PAK_EN, IMGO_EN
	ISP_WR32(CAMSV_REG_FMT_SEL(m_hwModule), 0x0);
	ISP_WR32(CAMSV_REG_INT_EN(m_hwModule), 0x0);

	//close  fbc
	//FBC on uni will be closed at the _disable() of uni_top
	//FBC of STT pipe will be closed at STT pipe
	ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), 0x0);

	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0x40000000|regVal);/*[30], DB_EN=1, enable double buffer*/

	buf_ctrl.module = (m_hwModule-2); /* transfer ISP_DEV_NODE_ENUM to ISP_IRQ_TYPE_ENUM */
	while (_clrPort--) {
		buf_ctrl.ctrl = ISP_RT_BUF_CTRL_CLEAR;
		buf_ctrl.buf_id = (enum _isp_dma_enum_)_dma[_clrPort];
		buf_ctrl.data_ptr = NULL;
		buf_ctrl.pExtend = 0;

		if (ISP_Buf_CTRL_FUNC_V4L2((unsigned long)&buf_ctrl))
			LOG_INF("ERROR:clear buf ctrl fail");
	}

	//reset later for non-forced stop
	if (bForce == MFALSE) {
		dprintk(3, "CAMSV TOP reset\n");
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x4); /*SW_RST: 1*/
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); /*SW_RST: 0*/
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x1); /*IMGO_RST_TRIG: 1*/

		while ((ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)) != 0x3) && i++ < 10000) { // Polling IMGO_RST_ST to 1
			dprintk(3, "CAMSV resetting...CAMSV_SW_CTL:0x%x\n", ISP_RD32(CAMSV_REG_SW_CTL(m_hwModule)));
		}
		ISP_WR32(CAMSV_REG_SW_CTL(m_hwModule), 0x0); // IMGO_RST_TRIG: 0
	}

	// CAMSV clock disable
	regVal = ISP_RD32(CAMSV_REG_CLK_EN(m_hwModule));
	/*[0]TG_DP_CK_EN=0, [2]PAK_DP_CK_EN=0, [15]DMA_DP_CK_EN=0*/
	ISP_WR32(CAMSV_REG_CLK_EN(m_hwModule), regVal&0xFFFF7FFA);

	m_bBusy = MFALSE;

	//register dump after stop()
	if (_cnt == waitTgIdleCount)
		LOG_INF("DUMP CAMSV REGISTER When cannot wait TG idle\n");

	dprintk(3, "CAMSV_TOP_CTRL::_disable-");

	return 0;
}

MUINT32 DMAO_CAMSV_GetCropXUnitBussize(MUINT32 input, MUINT32 pixelBit, MUINT32 bussize)
{
	switch (pixelBit) {
	case 10:
	case 12:
		return ((input * pixelBit) / ((bussize+1)<<3));
	default:
		return input;
	}
}

MUINT32 DMAO_CAMSV_GetCropXUnitPixel(MUINT32 input, MUINT32 pixelBit, MUINT32 bussize)
{
	switch (pixelBit) {
	case 10:
	case 12:
		return ((input * ((bussize+1)<<3)) / pixelBit);
	default:
		return input;
	}
}

int DMAO_CAMSV_config(struct IspDMACfg dma_cfg)
{
	unsigned int m_hwModule = dma_cfg.m_hwModule;
	unsigned int regVal;

	dprintk(3, "DMAO_CAMSV_B::_config+\n");

	dprintk(3, "memBuf pa(%x),memBuf ofst(%08X), Header addr(%08X)\n",
		dma_cfg.memBuf.base_pAddr,
		dma_cfg.memBuf.ofst_addr,
		dma_cfg.Header_Addr);

	{
		MUINT32 new_crop_x = 0;
		//Header_CAMSV_IMGO fh_imgo; // camsv no need to handle header
		ISP_WR32(CAMSV_REG_IMGO_XSIZE(m_hwModule), dma_cfg.size.xsize - 1);
		ISP_WR32(CAMSV_REG_IMGO_YSIZE(m_hwModule), dma_cfg.size.h - 1);
		ISP_WR32(CAMSV_REG_IMGO_STRIDE(m_hwModule), dma_cfg.size.stride);

		//
		dma_cfg.bus_size = DMAO_CAMSV_BusSizeCal(dma_cfg);

		//if (this->fmt_sel.Bits.TG1_FMT != SV_TG_FMT_RAW8) {
		switch (dma_cfg.bus_size) {
		case 0: //  8-bit bus size
			if (dma_cfg.size.stride % 1 != 0) {
				dprintk(3, "IMGO stride(%lu) need 1-alignment\n", dma_cfg.size.stride);
				return -1;
			}
			regVal = (ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule))|(1<<24)|(0<<16));
			ISP_WR32(CAMSV_REG_IMGO_STRIDE(m_hwModule), regVal);
			break;
		case 1: // 16-bit bus size
			if (dma_cfg.size.stride % 2 != 0) {
				dprintk(3, "IMGO stride(%lu) need 2-alignment\n", dma_cfg.size.stride);
				return -1;
			}
			regVal = (ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule))|(1<<24)|(1<<16));
			ISP_WR32(CAMSV_REG_IMGO_STRIDE(m_hwModule), regVal);
			break;
		case 3:// 32-bit bus size
			if (dma_cfg.size.stride % 4 != 0) {
				dprintk(3, "IMGO stride(%lu) need 4-alignment\n", dma_cfg.size.stride);
				return -1;
			}
			regVal = (ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule))|(1<<24)|(3<<16));
			ISP_WR32(CAMSV_REG_IMGO_STRIDE(m_hwModule), regVal);
			break;
		case 7:// 64-bit bus size
			if (dma_cfg.size.stride % 8 != 0) {
				dprintk(3, "IMGO stride(%lu) need 8-alignment\n", dma_cfg.size.stride);
				return -1;
			}
			regVal = (ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule))|(1<<24)|(7<<16));
			ISP_WR32(CAMSV_REG_IMGO_STRIDE(m_hwModule), regVal);
			break;
		}
		//}

		new_crop_x = DMAO_CAMSV_GetCropXUnitBussize(dma_cfg.crop.x, dma_cfg.pixel_byte, dma_cfg.bus_size);
		dprintk(3, "****** new_crop_x(%d), GetCropXUnitBussize(x %d, pixel_byte %d, bus_size %d)\n",
			new_crop_x, dma_cfg.crop.x, dma_cfg.pixel_byte, dma_cfg.bus_size);

		ISP_WR32(CAMSV_REG_IMGO_CROP(m_hwModule), ((dma_cfg.crop.y << 16) | new_crop_x));
		//reverse for FH below
		new_crop_x = DMAO_CAMSV_GetCropXUnitPixel(new_crop_x, dma_cfg.pixel_byte, dma_cfg.bus_size);
		dprintk(3, "****** new_crop_x(%d)\n", new_crop_x);

		ISP_WR32(CAMSV_REG_IMGO_CON(m_hwModule), 0x80000080);
		ISP_WR32(CAMSV_REG_IMGO_CON2(m_hwModule), 0x00020002);
		ISP_WR32(CAMSV_REG_IMGO_CON3(m_hwModule), 0x00020002);
	}

	ISP_RD32(CAMSV_REG_CLK_EN(m_hwModule));

	dprintk(3, "****** Reg(CAMSV_MODULE_EN)=0x%08x\n",
		ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_FMT_SEL)=0x%08x\n",
		ISP_RD32(CAMSV_REG_FMT_SEL(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_PAK)=0x%08x\n",
		ISP_RD32(CAMSV_REG_PAK(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_XSIZE)=0x%08x(%d)\n",
		ISP_RD32(CAMSV_REG_IMGO_XSIZE(m_hwModule)), ISP_RD32(CAMSV_REG_IMGO_XSIZE(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_YSIZE)=0x%08x(%d)\n",
		ISP_RD32(CAMSV_REG_IMGO_YSIZE(m_hwModule)), ISP_RD32(CAMSV_REG_IMGO_YSIZE(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_STRIDE)=0x%08x([15:0]:%d)\n",
		ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule)), (ISP_RD32(CAMSV_REG_IMGO_STRIDE(m_hwModule)))&0xFFFF);
	dprintk(3, "****** Reg(CAMSV_IMGO_CON)=0x%08x\n",
		ISP_RD32(CAMSV_REG_IMGO_CON(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_CON2)=0x%08x\n",
		ISP_RD32(CAMSV_REG_IMGO_CON2(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_CON3)=0x%08x\n",
		ISP_RD32(CAMSV_REG_IMGO_CON3(m_hwModule)));
	dprintk(3, "****** Reg(CAMSV_IMGO_CROP)=0x%08x\n",
		ISP_RD32(CAMSV_REG_IMGO_CROP(m_hwModule)));

	dprintk(3, "size(w %lu,h %lu,stride %lu,xsize %lu), pixel_byte(%d)\n",
		dma_cfg.size.w,
		dma_cfg.size.h,
		dma_cfg.size.stride,
		dma_cfg.size.xsize,
		dma_cfg.pixel_byte);

	dprintk(3, "crop(x %d,y %d,w %lu,h %lu),format(%d),fps(0x%x),cropX_inbussize(%d)\n",
		dma_cfg.crop.x,
		dma_cfg.crop.y,
		dma_cfg.crop.w,
		dma_cfg.crop.h,
		dma_cfg.format,
		dma_cfg.m_fps,
		DMAO_CAMSV_GetCropXUnitBussize(dma_cfg.crop.x,
		dma_cfg.pixel_byte, dma_cfg.bus_size));

	dprintk(3, "DMAO_CAMSV_B::_config-\n");

	return 0;
}

int DMAO_CAMSV_enable(struct IspDMACfg dma_cfg)
{
	unsigned int m_hwModule = dma_cfg.m_hwModule;
	unsigned int regVal;

	dprintk(3, "DMAO_CAMSV_B::_enable+\n");

	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
	ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0x00000010|regVal);/*[4], IMGO_EN=1*/
	regVal = ISP_RD32(CAMSV_REG_DMA_FRAME_HEADER_EN(m_hwModule));
	ISP_WR32(CAMSV_REG_DMA_FRAME_HEADER_EN(m_hwModule), 0x00000001|regVal);/*[0], FRAME_HEADER_EN_IMGO=1*/

	dprintk(3, "DMAO_CAMSV_B::_enable-\n");
	return 0;
}

int DMAO_CAMSV_disable(struct IspDMACfg dma_cfg)
{
	unsigned int m_hwModule = dma_cfg.m_hwModule;
	unsigned int regVal;

	dprintk(3, "DMAO_CAMSV_B::_disable+\n");

	{
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		ISP_WR32(CAMSV_REG_MODULE_EN(m_hwModule), 0xFFFFFFEF|regVal);/*[4], IMGO_EN=0*/
		regVal = ISP_RD32(CAMSV_REG_DMA_FRAME_HEADER_EN(m_hwModule));
		ISP_WR32(CAMSV_REG_DMA_FRAME_HEADER_EN(m_hwModule), 0xFFFFFFFE|regVal);/*[0], FRAME_HEADER_EN_IMGO=0*/
	}

	dprintk(3, "DMAO_CAMSV_B::_disable-\n");

	return 0;
}

int DMAO_CAMSV_setBaseAddr(struct IspDMACfg dma_cfg)
{
	unsigned int m_hwModule = dma_cfg.m_hwModule;

	dprintk(3, "DMAO_B::setBaseAddr+[]:pa(0x%x_0x%08X),ofst(0x%X)\n",
	dma_cfg.memBuf.base_pAddr,
	dma_cfg.Header_Addr,
	dma_cfg.memBuf.ofst_addr);
	if (dma_cfg.memBuf.ofst_addr != 0)
		dprintk(3, "support no damo offsetaddress,bypass offset setting\n");

	ISP_WR32(CAMSV_REG_IMGO_OFST_ADDR(m_hwModule), 0x0);
	ISP_WR32(CAMSV_REG_IMGO_BASE_ADDR(m_hwModule), (unsigned int)dma_cfg.memBuf.base_pAddr);

	return 0;
}

static MUINT32 DMAO_CAMSV_BusSizeCal(struct IspDMACfg dma_cfg)
{
	switch (dma_cfg.fmt_sel.Bits.TG1_FMT) {
	case SV_TG_FMT_YUV422:
		switch (dma_cfg.m_PixMode) {
		case ePixMode_1:
			return 1; // 16-bit
		case ePixMode_2:
			return 1; // 16-bit
		case ePixMode_4:
			return 3; // 32-bit
		default:
			LOG_INF("Unsopported pix mode: %d\n", dma_cfg.m_PixMode);
		}
		break;
	case SV_TG_FMT_JPG:
	//case SV_TG_FMT_RAW8: // jinn - remove
		switch (dma_cfg.m_PixMode) {
		case ePixMode_1:
				return 0; // 8-bit
		case ePixMode_2:
			return 1; // 16-bit
		case ePixMode_4:
			return 3; // 32-bit
		default:
			LOG_INF("Unsopported pix mode: %d\n", dma_cfg.m_PixMode);
		}
		break;
	case SV_TG_FMT_RAW8: // jinn - added
	case SV_TG_FMT_RAW10:
	case SV_TG_FMT_RAW12:
	case SV_TG_FMT_RAW14:
	default://bayer
		switch (dma_cfg.m_PixMode) {
		case ePixMode_1:
			return 1; // 16-bit
		case ePixMode_2:
			return 3; // 32-bit
		case ePixMode_4:
			return 7; // 64-bit
		default:
			LOG_INF("Unsopported pix mode: %d\n", dma_cfg.m_PixMode);
		}
	break;
	}
	LOG_INF("BusSizeCal fail\n");
	return 0;
}

bool CAMSV_BUF_CTRL_PipeCheck(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	struct ISP_RAW_INT_STATUS err_status = {0};
	bool chkrst = MTRUE;

	dprintk(3, "start PipeCheck when deque fail at wait signal\n");

	if (err_status.ispIntErr & SV_HW_IMGO_ERR_ST) { //SV_HW_IMGO_ERR_ST
		LOG_INF("all dmao err status:\n");
		CAMSV_PIPE_CHECK_DMAO_STATUS(camsv_buf_ctl);
		chkrst = MFALSE;
	} else
		LOG_INF("find no dma err\n");

	if (CAMSV_PIPE_CHECK_TG_CHECK(camsv_buf_ctl, err_status.ispIntErr) == MTRUE)
		dprintk(3, "TG check pass!\n");
	else
		chkrst = MFALSE;

	if ((chkrst == MTRUE) && (err_status.ispIntErr == 0)) {
		if (CAMSV_PIPE_CHECK_ENQUE_CHECK(camsv_buf_ctl) == MFALSE)
			goto EXIT;
		else
			dprintk(3, "find no err, plz look for previous err ,like enque flow err\n");
	}
	dprintk(3, "start dump CAMSV_%d register\n", m_hwModule);

EXIT:

	return MTRUE;
}

enum E_BC_STATUS CAMSV_BUF_CTRL_waitBufReady(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	#define _LOOP_  (5)
	enum E_BC_STATUS ret = eCmd_Pass;
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;
	struct ISP_WAIT_IRQ_ST irq;
	MUINT32 loopCnt = _LOOP_;
	char str[128] = {'\0'};
	MUINT32 FbcCnt;

	//fbc reg dbg log
	BUF_CTRL_CAMSV_IMGO_FBC_STATUS(camsv_buf_ctl);

	irq.Clear = ISP_IRQ_CLEAR_WAIT;
	irq.UserKey = 0;
	irq.Timeout = CAMSV_BUF_CTRL_estimateTimeout(camsv_buf_ctl, 1);
	dprintk(3, "irq.Timeout: %d\n", irq.Timeout);
	irq.St_type = SIGNAL_INT;
	irq.Status = SV_SW_PASS1_DON_ST;

	do {
		if (camsv_buf_ctl.m_buf_cnt != 0) {
			regVal = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL2(m_hwModule));
			FbcCnt = regVal&0x7F;/*[0-6], FBC_CNT*/

			if (FbcCnt < camsv_buf_ctl.m_buf_cnt) {
				if (loopCnt == _LOOP_) {
					dprintk(3,
						"dma:CAMSV_BUF_CTRL already have avail_buf on dram, bWaitBufReady = 0");
					return eCmd_Pass;
				}
				goto EXIT;
			} else {
				if (loopCnt == _LOOP_)
					snprintf(str, sizeof(str),
						"dma:CAMSV_BUF_CTRL start wait:[enque record:%d_%d],",
					camsv_buf_ctl.m_buf_cnt, FbcCnt);
				else {
					char _tmp[16];

					snprintf(_tmp, sizeof(_tmp), "[%d]time,", ((_LOOP_-loopCnt)+1));
					strncat(str, _tmp, strlen(_tmp));
				}
			}
		} else {
			if (loopCnt == _LOOP_) {
#define FALSE_PASS1_DONE
#ifdef FALSE_PASS1_DONE
				ret =  eCmd_Fail;
				goto EXIT;
#endif
			} else {//save how many times of wait_irq before sw enque
				char _tmp[16];

				snprintf(_tmp, sizeof(_tmp), "[%d],", ((_LOOP_-loopCnt)+1)+1);
				strncat(str, _tmp, strlen(_tmp));
			}
		}

	//if suspend
	if (CAMSV_BUF_CTRL_C_FSM_GetFSM(camsv_buf_ctl) == E_SUSPEND) {
		ret = eCmd_Suspending_Pass;
		goto EXIT;
	}

	irq.Clear = ISP_IRQ_CLEAR_NONE;

	} while (--loopCnt > 0);

EXIT:
	switch (ret) {
	case eCmd_Fail:
		if (camsv_buf_ctl.m_buf_cnt != 0) {
			LOG_INF("%s, m_buf_cnt(%d) waitbufready fail. start fail check",
				str, camsv_buf_ctl.m_buf_cnt);
			CAMSV_BUF_CTRL_PipeCheck(camsv_buf_ctl);
		} else {
			LOG_INF("%s, m_buf_cnt(%d), waitbufready fail is caused by no enque",
				str, camsv_buf_ctl.m_buf_cnt);
		}
		break;
	case eCmd_Pass:
		dprintk(3, "%s, waitbufready pass", str);
		break;
	case eCmd_Suspending_Pass:
		dprintk(3, "%s, suspend pass", str);
		break;
	default:
		LOG_INF("unsupported status:%d\n", ret);
		ret = eCmd_Fail;
	break;
	}
	return ret;
}

MINT32 CAMSV_BUF_CTRL_config(struct CAMSV_BUF_CTRL *camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl->m_hwModule;
	unsigned int regVal;

	dprintk(3, "BUF_CTRL_CAMSV_IMGO:CAMSV_BUF_CTRL::config+\n");

	ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), 0x0);
	regVal = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule));
	ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), regVal|0x00010000);/*[16], FBC_MODE=1*/

	camsv_buf_ctl->m_buf_cnt = 0;

	dprintk(3, "BUF_CTRL_CAMSV_IMGO:CAMSV_BUF_CTRL::config-\n");

	return 0;
}

MINT32 CAMSV_BUF_CTRL_enable(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;
	unsigned int m_sub_ratio = camsv_buf_ctl.m_sub_ratio;

	dprintk(3, "BUF_CTRL_CAMSV_IMGO:CAMSV_BUF_CTRL::_enable+\n");
	if (m_sub_ratio)
		dprintk(3, "subsample:0x%x\n", m_sub_ratio);
	else
		dprintk(3, "subsample:0x%x\n", 0);

	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule));/*[0], VFDATA_EN*/

	if ((regVal&0x1) == 1) { /* 0x1A050504 */
		LOG_INF("can't enable FBC at streaming\n");
		return 1;
	}

	regVal = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule));
	if (m_sub_ratio) {
		/*[24-31], SUB_RATIO=m_sub_ratio*/
		ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), (regVal&0x00FFFFFF)|(m_sub_ratio<<24));
	} else {
		/*[24-31], SUB_RATIO=0*/
		ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), regVal&0x00FFFFFF);
	}
	regVal = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule));
	/*[15], FBC_EN=1, [22], DMA_RING_EN=1*/
	ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), regVal|0x00408000);

	dprintk(3, "BUF_CTRL_CAMSV_IMGO:CAMSV_BUF_CTRL::_enable-\n");
	return 0;
}

MINT32 CAMSV_BUF_CTRL_disable(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;

	dprintk(3, "CAMSV_BUF_CTRL::_disable+\n");

	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule));/*[0], VFDATA_EN*/
	if ((regVal&0x1) == 1)
		dprintk(3, "FBC at streaming\n");

	ISP_WR32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule), 0x0);


	dprintk(3, "CAMSV_BUF_CTRL::_disable-\n");

	return 0;
}

bool CAMSV_BUF_CTRL_suspend(struct camsv_Module *camsv_m,
				unsigned int *arg)
{
	struct CAMSV_BUF_CTRL *camsv_buf_ctl;
	unsigned int m_hwModule;
	unsigned int regVal;
	bool ret = MTRUE;

	camsv_buf_ctl = &camsv_m->camsv_FbcImgo;
	m_hwModule = camsv_buf_ctl->m_hwModule;

	//lock state
	CAMSV_BUF_CTRL_C_FSM_SetFSM(E_NORMAL, MTRUE, camsv_buf_ctl);

	dprintk(3, "CAMSV_BUF_CTRL::suspend+, m_hwModule %d\n", m_hwModule);

	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule));/*[0], VFDATA_EN*/
	if ((regVal&0x1) == 0) {
		ret = MFALSE;
		//unlock
		CAMSV_BUF_CTRL_C_FSM_SetFSM(E_NORMAL, MFALSE, camsv_buf_ctl);
	} else {
		//ISP_VF_LOG
		camsv_VF_LOG(m_hwModule, ISP_IRQ_TYPE_INT_CAMSV_0_ST, 10);
		//no need to wait vsync.   pipe with cam's suspend
		camsv_buf_ctl->m_buf_cnt = 0;
		//unlock && change state
		CAMSV_BUF_CTRL_C_FSM_SetFSM(E_SUSPEND, MFALSE, camsv_buf_ctl);
	}

	return ret;
}

bool CAMSV_BUF_CTRL_resume(struct camsv_Module *camsv_m,
				unsigned int *arg)
{
	struct CAMSV_BUF_CTRL *camsv_buf_ctl;
	unsigned int m_hwModule;
	unsigned int regVal;
	bool ret = MTRUE;

	camsv_buf_ctl = &camsv_m->camsv_FbcImgo;
	m_hwModule = camsv_buf_ctl->m_hwModule;

	//lock state
	CAMSV_BUF_CTRL_C_FSM_SetFSM(E_NORMAL, MTRUE, camsv_buf_ctl);

	dprintk(3, "CAMSV_BUF_CTRL::resume+ m_hwModule %d\n", m_hwModule);
	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule));/*[0], VFDATA_EN*/
	if ((regVal&0x1) == 1) {
		ret = MFALSE;
		//unlock
		CAMSV_BUF_CTRL_C_FSM_SetFSM(E_NORMAL, MFALSE, camsv_buf_ctl);
	} else {
		//ISP_VF_LOG
		camsv_VF_LOG(m_hwModule, ISP_IRQ_TYPE_INT_CAMSV_0_ST, 11);
		//unlock
		CAMSV_BUF_CTRL_C_FSM_SetFSM(E_RESUME, MFALSE, camsv_buf_ctl);
	}

	return ret;
}

static bool CAMSV_BUF_CTRL_C_FSM_SetFSM(enum E_STATE state, bool lock, struct CAMSV_BUF_CTRL *camsv_buf_ctl)
{
	bool ret = MTRUE;

	if (lock)
		return ret;

	dprintk(3, "target op:%d, current op:%d\n", state, camsv_buf_ctl->m_FSM.m_State);
	switch (state) {
	case E_NORMAL:
		if (camsv_buf_ctl->m_FSM.m_State != E_NORMAL)
			ret = MFALSE;
		break;
	case E_SUSPEND:
		if (camsv_buf_ctl->m_FSM.m_State == E_NORMAL)
			camsv_buf_ctl->m_FSM.m_State = E_SUSPEND;
		else
			ret = MFALSE;
		break;
	case E_RESUME:
		if (camsv_buf_ctl->m_FSM.m_State == E_SUSPEND)
			camsv_buf_ctl->m_FSM.m_State = E_NORMAL;
		break;
	default:
		ret = MFALSE;
		break;
	}

	if (ret != MTRUE)
		LOG_INF("error: target op:%d, current op:%d\n", state, camsv_buf_ctl->m_FSM.m_State);
	return ret;
}

static enum E_STATE CAMSV_BUF_CTRL_C_FSM_GetFSM(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	return camsv_buf_ctl.m_FSM.m_State;
}


static MUINT32 CAMSV_BUF_CTRL_estimateTimeout(struct CAMSV_BUF_CTRL camsv_buf_ctl, MUINT32 subSample)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	MUINT32 _t_ms = (camsv_buf_ctl.m_recentFrmTimeMs[m_hwModule][0] >=
		camsv_buf_ctl.m_recentFrmTimeMs[m_hwModule][1]) ?
		camsv_buf_ctl.m_recentFrmTimeMs[m_hwModule][0] :
		camsv_buf_ctl.m_recentFrmTimeMs[m_hwModule][1];

	_t_ms *= subSample;
	_t_ms = (_t_ms < MIN_GRPFRM_TIME_MS) ? MIN_GRPFRM_TIME_MS : _t_ms;
	_t_ms *= 2;

	return _t_ms;
}

/**
 *    check whether this fail is caused by some dmao waiting for enque or not
 *    no rsso check
 */
static bool CAMSV_PIPE_CHECK_ENQUE_CHECK(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;
	bool rst = MTRUE;
	MUINT32 imgo_en;
	MUINT32 imgo_fbc;

	regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));/*[4], IMGO_EN*/
	imgo_en = (regVal & 0x10);

	if (imgo_en) {
		imgo_fbc = (0x7F & ISP_RD32(CAMSV_REG_FBC_IMGO_CTL2(m_hwModule)));/*[0-6], FBC_CNT*/
		if (imgo_fbc == 0) {
			LOG_INF("IMGO have no enque record\n");
			rst = MFALSE;
		}
	}

	return rst;
}

static bool CAMSV_PIPE_CHECK_DMAO_STATUS(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;
	MUINT32 dma_err[_camsv_max_];

	memcpy((void *)dma_err, &g_DmaErr_CAM[m_hwModule], sizeof(unsigned int)*_camsv_max_);

	if (dma_err[0] & 0xffff) {
		regVal = ISP_RD32(CAMSV_REG_MODULE_EN(m_hwModule));
		LOG_INF("[cam dmao:0x%x]IMGO ERR:0x%x\n",
		regVal,
		dma_err[0]);
	} else
		LOG_INF("read no cur dma_err err status\n");

	return MTRUE;
}

static bool CAMSV_PIPE_CHECK_TG_CHECK(struct CAMSV_BUF_CTRL camsv_buf_ctl, MUINT32 intErrStatus)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;
	unsigned int regVal;
	bool rst = MTRUE;
	union CAMSV_REG_TG_SEN_GRAB_PXL TG_W;
	union CAMSV_REG_TG_SEN_GRAB_LIN TG_H;
	MUINT32 TG_IN_W, TG_IN_V;
	MUINT32 TG_IN_W_R, TG_IN_V_R;
	MUINT32 DATA_CNT_R;
	MUINT32 tmp;
	union CAMSV_REG_INT_STATUS_U irqStatCheck;

	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(m_hwModule));/*[0], VFDATA_EN*/
	if ((regVal & 0x1) == 0) {
		LOG_INF("viewfinder is not opened yet,flase alarm\n");
		rst = MTRUE;
		goto EXIT;
	}

	irqStatCheck.Raw = intErrStatus;

	if (irqStatCheck.Bits.TG_GBERR_ST_T)
		rst = MFALSE;

	TG_W.Raw = ISP_RD32(CAMSV_REG_TG_SEN_GRAB_PXL(m_hwModule));
	TG_H.Raw = ISP_RD32(CAMSV_REG_TG_SEN_GRAB_LIN(m_hwModule));
	/*[16-30], PXL_CNT*/
	TG_IN_W = (0x7FFF0000 & ISP_RD32(CAMSV_REG_TG_FRMSIZE_ST(m_hwModule))) >> 16;
	/*[0-13], LINE_CNT*/
	TG_IN_V = (0x00003FFF & ISP_RD32(CAMSV_REG_TG_FRMSIZE_ST(m_hwModule)));
	/*[16-30], PXL_CNT*/
	TG_IN_W_R = (0x7FFF0000 & ISP_RD32(CAMSV_REG_TG_FRMSIZE_ST_R(m_hwModule))) >> 16;
	/*[0-13], LINE_CNT*/
	TG_IN_V_R = (0x00003FFF & ISP_RD32(CAMSV_REG_TG_FRMSIZE_ST_R(m_hwModule)));
	DATA_CNT_R = ISP_RD32(CAMSV_REG_TG_DAT_NO_R(m_hwModule));/*[0-31], DAT_NO*/

	if (TG_IN_W < (TG_W.Bits.PXL_E - TG_W.Bits.PXL_S)) {
		LOG_INF("seninf horizontal data is small than grab window_w:%d_%d\n",
			TG_IN_W, (TG_W.Bits.PXL_E - TG_W.Bits.PXL_S));
		rst = MFALSE;
	}
	if (TG_IN_V < (TG_H.Bits.LIN_E - TG_H.Bits.LIN_S)) {
		LOG_INF("seninf vertical data is small than grab window_v:%d_%d\n",
			TG_IN_V, (TG_H.Bits.LIN_E - TG_H.Bits.LIN_S));
		rst = MFALSE;
	}

	/*[8-13], TG_CAM_CS*/
	tmp = (0x00003F00 & ISP_RD32(CAMSV_REG_TG_INTER_ST(m_hwModule))) >> 8;
	switch (tmp) {
	case 2: //
	case 16:
		if (TG_IN_W_R != TG_IN_W) {
			regVal = ISP_RD32(CAMSV_REG_TG_DAT_NO_R(m_hwModule));/*[0-31], DAT_NO*/
			if (regVal == DATA_CNT_R) {
				LOG_INF(
					"seninf have no input data for over 1ms when TG is under exposure,cur data:0x%x\n",
					DATA_CNT_R);
				rst = MFALSE;
			}
		}
		break;
	default:
		LOG_INF("TG is in idle status:0x%x\n", tmp);
		rst = MTRUE;
		break;
	}

	if (rst == MFALSE)
		LOG_INF("TG checkl fail\n");

EXIT:

	return rst;

}

static void BUF_CTRL_CAMSV_IMGO_FBC_STATUS(struct CAMSV_BUF_CTRL camsv_buf_ctl)
{
	unsigned int m_hwModule = camsv_buf_ctl.m_hwModule;

	dprintk(3, "BUF_CTRL_CAMSV_IMGO::FBC_STATUS: 0x%08x_0x%08x, m_buf_cnt(%d)\n",
		ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(m_hwModule)),
		ISP_RD32(CAMSV_REG_FBC_IMGO_CTL2(m_hwModule)),
		camsv_buf_ctl.m_buf_cnt
	);
}

void CAM_TIMESTAMP_CAMSV_Enable(struct CAMSV_TIMESTAMP camsv_timestamp)
{
	unsigned int m_hwModule = camsv_timestamp.m_hwModule;
	unsigned int regVal;

	regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(m_hwModule));
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(m_hwModule), (0x00010000|regVal)); /*[16], TIME_STP_EN=1*/
}

bool CAM_TIMESTAMP_CAMSV_TimeStamp_SrcClk(struct CAMSV_TIMESTAMP camsv_timestamp)
{
	enum TSTMP_MODE m_stmpMode = camsv_timestamp.m_stmpMode;
	MUINT32 m_TimeClk = camsv_timestamp.m_TimeClk;
	unsigned int m_hwModule = camsv_timestamp.m_hwModule;
	unsigned int regVal;

	//clk : 10 -> 1Mhz, 20 -> 2Mhz
	LOG_INF("ClkSrc : %d Hz, m_hwModule %d\n", m_TimeClk*100000, m_hwModule);

	if (m_stmpMode == LOCAL_MODE) {
		regVal = ISP_RD32(CAMSV_REG_TIME_STAMP_CTL(m_hwModule));
		ISP_WR32(CAMSV_REG_TIME_STAMP_CTL(m_hwModule), (0xFFFFFFFE&regVal)); /*[0], TG_TIME_STAMP_SEL=0*/
	} else {
		regVal = ISP_RD32(CAMSV_REG_TIME_STAMP_CTL(m_hwModule));
		ISP_WR32(CAMSV_REG_TIME_STAMP_CTL(m_hwModule), (0x00000001|regVal)); /*[0], TG_TIME_STAMP_SEL=1*/
	}

	return MTRUE;
}

/*******************************************************************************
 *	V4L2 CamSV configs end
 ********************************************************************************/

/*******************************************************************************
 *
 ********************************************************************************/
static void ISP_EnableClock(bool En)
{
	if (En) {
		int cg_con1 = 0, cg_con2 = 0;
		/*LOG_INF("CCF:prepare_enable clk");*/
		spin_lock(&(IspInfo.SpinLockClock));
		G_u4EnableClockCount++;
		spin_unlock(&(IspInfo.SpinLockClock));
		cg_con1 = ISP_RD32(CAMSYS_REG_CG_CON);
		CamSv_Pwn_On();
		Prepare_Enable_ccf_clock(); /* !!cannot be used in spinlock!! */
		cg_con2 = ISP_RD32(CAMSYS_REG_CG_CON);

		LOG_INF("camsys cg org:0x%x new:0x%x enableCount:%d\n",
			cg_con1, cg_con2, G_u4EnableClockCount);

		/* Disable CAMSYS_HALT1_EN: LSCI & BPCI, To avoid ISP halt keep arise */
		LOG_INF("###### NEED UPDATE CAMSYS_HALT1_EN: LSCI & BPCI SETTING #######\n");
	} else {                /* Disable clock. */
		/*LOG_INF("CCF:disable_unprepare clk\n");*/
		spin_lock(&(IspInfo.SpinLockClock));
		if (G_u4EnableClockCount == 0) {
			spin_unlock(&(IspInfo.SpinLockClock));
			LOG_INF("G_u4EnableClockCount aleady be 0, do nothing\n");
			return;
		}

		G_u4EnableClockCount--;
		spin_unlock(&(IspInfo.SpinLockClock));
		Disable_Unprepare_ccf_clock(); /* !!cannot be used in spinlock!! */
		CamSv_Pwn_Off();
	}
}

/*******************************************************************************
 *
 ********************************************************************************/
static inline void ISP_Reset(int module)
{
	LOG_DBG(" Reset module(%d), CAMSYS clk gate(0x%x)\n",
		module, ISP_RD32(CAMSYS_REG_CG_CON));

	switch (module) {
	case ISP_CAMSV0_IDX:
	case ISP_CAMSV1_IDX:
	case ISP_CAMSV2_IDX:
	case ISP_CAMSV3_IDX:
	case ISP_CAMSV4_IDX:
	case ISP_CAMSV5_IDX: {
		/* Reset CAMSV flow */
		ISP_WR32(CAMSV_REG_SW_CTL(module), 0x4); /* SW_RST: 1 */
		ISP_WR32(CAMSV_REG_SW_CTL(module), 0x0); /* SW_RST: 0 */
		ISP_WR32(CAMSV_REG_SW_CTL(module), 0x1); /* IMGO_RST_TRIG: 1 */
		while (ISP_RD32(CAMSV_REG_SW_CTL(module)) != 0x3) { /* Polling IMGO_RST_ST to 1 */
			LOG_DBG("CAMSV resetting... module:%d\n", module);
		}
		ISP_WR32(CAMSV_REG_SW_CTL(module), 0x0); /* IMGO_RST_TRIG: 0 */

		break;
	}
	default:
		LOG_NOTICE("Not support reset module:%d\n", module);
		break;
	}
}

/*******************************************************************************
 *
 ********************************************************************************/
static long ISP_Buf_CTRL_FUNC_V4L2(unsigned long Param)
{
	int Ret = 0;
	enum _isp_dma_enum_ rt_dma;
	unsigned int i = 0;
	struct ISP_BUFFER_CTRL_STRUCT         rt_buf_ctrl;

	/*  */
	if ((void __user *)Param == NULL)  {
		LOG_NOTICE("[rtbc]NULL Param");
		return -EFAULT;
	}
	/*  */
	memcpy(&rt_buf_ctrl, (void *)Param, sizeof(struct ISP_BUFFER_CTRL_STRUCT));
	{
		if (rt_buf_ctrl.module >= ISP_IRQ_TYPE_AMOUNT) {
			LOG_NOTICE("[rtbc]not supported module:0x%x\n", rt_buf_ctrl.module);
			return -EFAULT;
		}

		if (pstRTBuf[rt_buf_ctrl.module] == NULL)  {
			LOG_NOTICE("[rtbc]NULL pstRTBuf, module:0x%x\n", rt_buf_ctrl.module);
			return -EFAULT;
		}

		rt_dma = rt_buf_ctrl.buf_id;
		if (rt_dma >= _camsv_max_) {
			LOG_NOTICE("[rtbc]buf_id error:0x%x\n", rt_dma);
			return -EFAULT;
		}

		/*  */
		switch (rt_buf_ctrl.ctrl) {
		case ISP_RT_BUF_CTRL_CLEAR:
			/*  */
			if (IspInfo.DebugMask & ISP_DBG_BUF_CTRL)
				LOG_INF("[rtbc][%d][CLEAR]:rt_dma(%d)\n", rt_buf_ctrl.module, rt_dma);
			/*  */

			memset((void *)IspInfo.IrqInfo.LastestSigTime_usec[rt_buf_ctrl.module],
				0, sizeof(unsigned int) * 32);
			memset((void *)IspInfo.IrqInfo.LastestSigTime_sec[rt_buf_ctrl.module],
				0, sizeof(unsigned int) * 32);
			/* remove, cause clear will be involked only when current module r totally stopped */
			/* spin_lock_irqsave(&(IspInfo.SpinLockIrq[irqT_Lock]), flags); */

			/* reset active record*/
			pstRTBuf[rt_buf_ctrl.module]->ring_buf[rt_dma].active = MFALSE;
			memset((char *)&pstRTBuf[rt_buf_ctrl.module]->ring_buf[rt_dma],
				0x00, sizeof(struct ISP_RT_RING_BUF_INFO_STRUCT));
			/* init. frmcnt before vf_en */
			for (i = 0; i < ISP_RT_BUF_SIZE; i++)
				pstRTBuf[rt_buf_ctrl.module]->ring_buf[rt_dma].data[i].image.frm_cnt =
					_INVALID_FRM_CNT_;

			switch (rt_buf_ctrl.module) {
			case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
			case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
			case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
			case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
			case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
			case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
				if (pstRTBuf[rt_buf_ctrl.module]->ring_buf[_camsv_imgo_].active == MFALSE) {
					sof_count[rt_buf_ctrl.module] = 0;
					g1stSof[rt_buf_ctrl.module] = MTRUE;
					g_ISPIntStatus[rt_buf_ctrl.module].ispIntErr = 0;
					g_ISPIntStatus[rt_buf_ctrl.module].ispInt3Err = 0;
					g_ISPIntStatus_SMI[rt_buf_ctrl.module].ispIntErr = 0;
					g_ISPIntStatus_SMI[rt_buf_ctrl.module].ispInt3Err = 0;
					pstRTBuf[rt_buf_ctrl.module]->dropCnt = 0;
					pstRTBuf[rt_buf_ctrl.module]->state = 0;
				}

				break;
			default:
				LOG_NOTICE("unsupported module:0x%x\n", rt_buf_ctrl.module);
				break;
			}

			/* spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[irqT_Lock]), flags); */

			break;
		case ISP_RT_BUF_CTRL_DMA_EN: {
			unsigned char array[_camsv_max_];
			unsigned int z;
			unsigned char *pExt;

			if (rt_buf_ctrl.pExtend == NULL) {
				LOG_NOTICE("NULL pExtend");
				Ret = -EFAULT;
				break;
			}

			pExt = (unsigned char *)(rt_buf_ctrl.pExtend);
			for (z = 0; z < _camsv_max_; z++) {
				if (get_user(array[z], (unsigned char *)pExt) == 0) {
					pstRTBuf[rt_buf_ctrl.module]->ring_buf[z].active = array[z];
					if (IspInfo.DebugMask & ISP_DBG_BUF_CTRL)
						LOG_INF("[rtbc][DMA_EN]:dma_%d:%d", z, array[z]);
				} else {
					LOG_NOTICE("[rtbc][DMA_EN]:get_user failed(%d)", z);
					Ret = -EFAULT;
				}
				pExt++;
			}
		}
		break;
		case ISP_RT_BUF_CTRL_MAX:   /* Add this to remove build warning. */
			/* Do nothing. */
			break;

		}
	}

	return Ret;
}

/*******************************************************************************
 *
 ********************************************************************************/
static int ISP_WaitIrq(struct ISP_WAIT_IRQ_STRUCT *WaitIrq)
{
	int Ret = 0, Timeout = WaitIrq->EventInfo.Timeout;
	unsigned long flags; /* old: unsigned int flags;*//* FIX to avoid build warning */
	unsigned int irqStatus;

	int idx = my_get_pow_idx(WaitIrq->EventInfo.Status);
	struct timeval time_getrequest;
	struct timeval time_ready2return;
	bool freeze_passbysigcnt = false;
	unsigned long long  sec = 0;
	unsigned long       usec = 0;

	/* do_gettimeofday(&time_getrequest); */
	sec = cpu_clock(0);     /* ns */
	do_div(sec, 1000);    /* usec */
	usec = do_div(sec, 1000000);    /* sec and usec */
	time_getrequest.tv_usec = usec;
	time_getrequest.tv_sec = sec;

	if (WaitIrq->Type >= ISP_IRQ_TYPE_AMOUNT) {
		LOG_NOTICE("WaitIrq: type error(%d)", WaitIrq->Type);
		return -EFAULT;
	}

	if (WaitIrq->EventInfo.St_type >= ISP_IRQ_ST_AMOUNT) {
		LOG_NOTICE("WaitIrq: st_type error(%d)", WaitIrq->EventInfo.St_type);
		return -EFAULT;
	}

	if (WaitIrq->EventInfo.UserKey >= IRQ_USER_NUM_MAX || WaitIrq->EventInfo.UserKey < 0) {
		LOG_NOTICE("WaitIrq: userkey error(%d)", WaitIrq->EventInfo.UserKey);
		return -EFAULT;
	}

#ifdef ENABLE_WAITIRQ_LOG
	/* Debug interrupt */
	if (IspInfo.DebugMask & ISP_DBG_INT) {
		if (WaitIrq->EventInfo.Status & IspInfo.IrqInfo.Mask[WaitIrq->Type][WaitIrq->EventInfo.St_type]) {
			if (WaitIrq->EventInfo.UserKey > 0) {
				LOG_INF("+WaitIrq Clear(%d), Type(%d), Status(0x%08x), Timeout(%d/%d),user(%d)\n",
					WaitIrq->EventInfo.Clear,
					WaitIrq->Type,
					WaitIrq->EventInfo.Status,
					Timeout, WaitIrq->EventInfo.Timeout,
					WaitIrq->EventInfo.UserKey);
			}
		}
	}
#endif

	/* 1. wait type update */
	if (WaitIrq->EventInfo.Clear == ISP_IRQ_CLEAR_STATUS) {
		spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
/* LOG_DBG("WARNING: Clear(%d), Type(%d): IrqStatus(0x%08X) has been cleared",
 * WaitIrq->EventInfo.Clear,WaitIrq->Type,IspInfo.IrqInfo.Status[WaitIrq->Type]);
 */
		IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey] &=
		(~WaitIrq->EventInfo.Status);
		spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
		return Ret;
	}
	{
		spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
		if (WaitIrq->EventInfo.Status &
		IspInfo.IrqInfo.MarkedFlag[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey]) {
			spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
			/* force to be non_clear wait if marked before, and check the request wait timing */
			/* if the entry time of wait request after mark is before signal, */
			/* we freese the counting for passby signal */
			/*  */
			/* v : kernel receive mark request */
			/* o : kernel receive wait request */
			/* : return to user */
			/*  */
			/* case: freeze is true, and passby signal count = 0 */
			/*  */
			/* |                                              | */
			/* |                                  (wait)    | */
			/* |       v-------------o++++++ | */
			/* |                                              | */
			/* Sig                                            Sig */
			/*  */
			/* case: freeze is false, and passby signal count = 1 */
			/*  */
			/* |                                              | */
			/* |                                              | */
			/* |       v---------------------- |-o  (return) */
			/* |                                              | */
			/* Sig                                            Sig */
			/*  */

			freeze_passbysigcnt = !(ISP_GetIRQState(WaitIrq->Type, WaitIrq->EventInfo.St_type,
				WaitIrq->EventInfo.UserKey, WaitIrq->EventInfo.Status));
		} else {
			spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

			if (WaitIrq->EventInfo.Clear == ISP_IRQ_CLEAR_WAIT) {
				spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
				if (IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type]
					[WaitIrq->EventInfo.UserKey] & WaitIrq->EventInfo.Status)
					IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type]
					[WaitIrq->EventInfo.UserKey] &= (~WaitIrq->EventInfo.Status);

				spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
			} else if (WaitIrq->EventInfo.Clear == ISP_IRQ_CLEAR_ALL) {
				spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

				IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type]
					[WaitIrq->EventInfo.UserKey] = 0;
				spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
			}
		}
	}

	/* Store irqinfo status in here to redeuce time of spin_lock_irqsave */
	spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
	irqStatus = IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey];
	spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

	if (WaitIrq->EventInfo.Clear == ISP_IRQ_CLEAR_NONE) {
		if (IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey]
			& WaitIrq->EventInfo.Status) {
#ifdef ENABLE_WAITIRQ_LOG
			LOG_INF("Already have irq!!!: WaitIrq Timeout(%d) Clear(%d), Type(%d), StType(%d)",
			", IrqStatus(0x%08x), WaitStatus(0x%08x), Timeout(%d), userKey(%d)\n",
				WaitIrq->EventInfo.Timeout,
				WaitIrq->EventInfo.Clear,
				WaitIrq->Type,
				WaitIrq->EventInfo.St_type,
				irqStatus,
				WaitIrq->EventInfo.Status,
				WaitIrq->EventInfo.Timeout,
				WaitIrq->EventInfo.UserKey);
#endif
			goto NON_CLEAR_WAIT;
		}
	}

#ifdef ENABLE_WAITIRQ_LOG
	LOG_INF("before wait: Clear(%d) Type(%d) StType(%d) Sts(0x%08x) WaitSts(0x%08x) Timeout(%d) userKey(%d)\n",
		WaitIrq->EventInfo.Clear,
		WaitIrq->Type,
		WaitIrq->EventInfo.St_type,
		irqStatus,
		WaitIrq->EventInfo.Status,
		WaitIrq->EventInfo.Timeout,
		WaitIrq->EventInfo.UserKey);
#endif
	//LOG_INF("1 Timeout %d\n", Timeout);
	/* 2. start to wait signal */
	Timeout = wait_event_interruptible_timeout(
			  IspInfo.WaitQueueHead[WaitIrq->Type],
			  ISP_GetIRQState(WaitIrq->Type, WaitIrq->EventInfo.St_type, WaitIrq->EventInfo.UserKey,
			  WaitIrq->EventInfo.Status),
			  ISP_MsToJiffies(WaitIrq->EventInfo.Timeout));

	//LOG_INF("2 Timeout %d\n", Timeout);

	/* check if user is interrupted by system signal */
	if ((Timeout != 0) && (!ISP_GetIRQState(WaitIrq->Type, WaitIrq->EventInfo.St_type, WaitIrq->EventInfo.UserKey,
		WaitIrq->EventInfo.Status))) {
		LOG_INF("interrupted by system signal,return value(%d),irq Type/User/Sts(0x%x/%d/0x%x)\n",
			Timeout, WaitIrq->Type, WaitIrq->EventInfo.UserKey, WaitIrq->EventInfo.Status);
		Ret = -ERESTARTSYS;  /* actually it should be -ERESTARTSYS */
		goto EXIT;
	}
	/* timeout */
	if (Timeout == 0) {
		/* Store irqinfo status in here to redeuce time of spin_lock_irqsave */
		spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
		irqStatus =
		IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey];
		spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

		LOG_NOTICE(
		"ERRRR WaitIrq Clear(%d) Type(%d) StType(%d) Status(0x%08X) WaitStatus(0x%08X) Timeout(%d) key(%d)\n",
		WaitIrq->EventInfo.Clear,
		WaitIrq->Type,
		WaitIrq->EventInfo.St_type,
		irqStatus,
		WaitIrq->EventInfo.Status,
		WaitIrq->EventInfo.Timeout,
		WaitIrq->EventInfo.UserKey);

		Ret = -EFAULT;
		goto EXIT;
	}
#ifdef ENABLE_WAITIRQ_LOG
	else {
		/* Store irqinfo status in here to redeuce time of spin_lock_irqsave */
		spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
		irqStatus =
			IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey];
		spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

		LOG_INF(
		"Done WaitIrq Clear(%d) Type(%d) StType(%d) Status(0x%08x) WaitStatus(0x%08x) Timeout(%d) key(%d)\n",
		WaitIrq->EventInfo.Clear,
		WaitIrq->Type,
		WaitIrq->EventInfo.St_type,
		irqStatus,
		WaitIrq->EventInfo.Status,
		WaitIrq->EventInfo.Timeout,
		WaitIrq->EventInfo.UserKey);
	}
#endif

NON_CLEAR_WAIT:
	/* 3. get interrupt and update time related information that would be return to user */
	/* do_gettimeofday(&time_ready2return); */
	sec = cpu_clock(0);     /* ns */
	do_div(sec, 1000);    /* usec */
	usec = do_div(sec, 1000000);    /* sec and usec */
	time_ready2return.tv_usec = usec;
	time_ready2return.tv_sec = sec;


	spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
	IspInfo.IrqInfo.Status[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey]
		&= (~WaitIrq->EventInfo.Status); /* clear the status if someone get the irq */
	spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);

	LOG_INF(
		"Done WaitIrq Clear(%d) Type(%d) StType(%d) Status(0x%08x) WaitStatus(0x%08x) Timeout(%d) key(%d)\n",
		WaitIrq->EventInfo.Clear,
		WaitIrq->Type,
		WaitIrq->EventInfo.St_type,
		irqStatus,
		WaitIrq->EventInfo.Status,
		WaitIrq->EventInfo.Timeout,
		WaitIrq->EventInfo.UserKey);

EXIT:
	/* 4. clear mark flag / reset marked time / reset time related infor and passedby signal count */
	spin_lock_irqsave(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);
	if (WaitIrq->EventInfo.Status &
	IspInfo.IrqInfo.MarkedFlag[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey]) {
		IspInfo.IrqInfo.MarkedFlag[WaitIrq->Type][WaitIrq->EventInfo.St_type][WaitIrq->EventInfo.UserKey] &=
		(~WaitIrq->EventInfo.Status);
		IspInfo.IrqInfo.MarkedTime_usec[WaitIrq->Type][idx][WaitIrq->EventInfo.UserKey] = 0;
		IspInfo.IrqInfo.MarkedTime_sec[WaitIrq->Type][idx][WaitIrq->EventInfo.UserKey] = 0;
		IspInfo.IrqInfo.PassedBySigCnt[WaitIrq->Type][idx][WaitIrq->EventInfo.UserKey] = 0;
	}
	spin_unlock_irqrestore(&(IspInfo.SpinLockIrq[WaitIrq->Type]), flags);


	return Ret;
}


#ifdef ENABLE_KEEP_ION_HANDLE
/*******************************************************************************
 *
 ********************************************************************************/
static void ISP_ion_init(void)
{
	if (!pIon_client && g_ion_device)
		pIon_client = ion_client_create(g_ion_device, "camera_isp");

	if (!pIon_client) {
		LOG_NOTICE("invalid ion client!\n");
		return;
	}

	if (IspInfo.DebugMask & ISP_DBG_ION_CTRL)
		LOG_INF("create ion client 0x%p\n", pIon_client);
}

/*******************************************************************************
 *
 ********************************************************************************/
static void ISP_ion_uninit(void)
{
	if (!pIon_client) {
		LOG_NOTICE("invalid ion client!\n");
		return;
	}

	if (IspInfo.DebugMask & ISP_DBG_ION_CTRL)
		LOG_INF("destroy ion client 0x%p\n", pIon_client);

	ion_client_destroy(pIon_client);

	pIon_client = NULL;
}

/*******************************************************************************
 *
 ********************************************************************************/
static void ISP_ion_free_handle(struct ion_client *client, struct ion_handle *handle)
{
	if (!client) {
		LOG_NOTICE("invalid ion client!\n");
		return;
	}
	if (!handle)
		return;

	if (IspInfo.DebugMask & ISP_DBG_ION_CTRL)
		LOG_INF("[ion_free_hd] Hd(0x%p)\n", handle);

	ion_free(client, handle);

}

/*******************************************************************************
 *
 ********************************************************************************/
static void ISP_ion_free_handle_by_module(unsigned int module)
{
	int i, j;
	int nFd;
	struct ion_handle *p_IonHnd;
	struct T_ION_TBL *ptbl = &gION_TBL[module];

	if (IspInfo.DebugMask & ISP_DBG_ION_CTRL)
		LOG_INF("[ion_free_hd_by_module]%d\n", module);

	for (i = 0; i < _dma_max_wr_; i++) {
		unsigned int jump = i*_ion_keep_max_;

		for (j = 0; j < _ion_keep_max_ ; j++) {
			spin_lock(&(ptbl->pLock[i]));
			/* */
			if (ptbl->pIonFd[jump + j] == 0) {
				spin_unlock(&(ptbl->pLock[i]));
				continue;
			}
			nFd = ptbl->pIonFd[jump + j];
			p_IonHnd = ptbl->pIonHnd[jump + j];
			/* */
			ptbl->pIonFd[jump + j] = 0;
			ptbl->pIonHnd[jump + j] = NULL;
			ptbl->pIonCt[jump + j] = 0;
			spin_unlock(&(ptbl->pLock[i]));
			/* */
			if (IspInfo.DebugMask & ISP_DBG_ION_CTRL) {
				LOG_INF("ion_free: dev(%d)dma(%d)j(%d)fd(%d)Hnd(0x%p)\n",
					module, i, j, nFd, p_IonHnd);
			}
			ISP_ion_free_handle(pIon_client, p_IonHnd);/*can't in spin_lock*/
		}
	}
}

#endif

/**************** Videobuf2 interface ****************/

static void camsv_buffer_done(struct camsv_Module *camsv_m)
{
	struct list_head	*capture = &camsv_m->capture;
	struct camsv_buffer *bufs;
	int i = 0;
	unsigned int next;
	int bufs_queued_counter = camsv_m->bufs_queued.counter;

	next = (((int)(camsv_m->bufs_next-bufs_queued_counter)) >= 0 ?
		(camsv_m->bufs_next-bufs_queued_counter) :
		(CAMSV_MAX_BUFFERS+camsv_m->bufs_next-bufs_queued_counter));

	dprintk(4,
		"%s &camsvq->capture[0] %p, &camsvq->bufs[0] %p, bufs_queued %d, camsvq->bufs_next %d, next %d\n",
		__func__, &camsv_m->capture,
		&camsv_m->bufs[0], bufs_queued_counter, camsv_m->bufs_next, next);

	bufs = list_first_entry(capture, struct camsv_buffer, queue);

	dprintk(4, "bufs %p\n", bufs);

	if (bufs) {
		dprintk(4, "bufs_userptr %lx, %lx, vb2_queue %p\n",
			bufs->vbb.vb2_buf.planes[0].m.userptr,
			bufs->vbb.vb2_buf.planes[1].m.userptr,
			bufs->vbb.vb2_buf.vb2_queue);

		for (i = next; i < (next+bufs_queued_counter); i++) {
			/* Find out which buffer(s) are ready */
			if (camsv_m->bufs[i]) {
				do {
					vb2_buffer_done(&camsv_m->bufs[i]->vbb.vb2_buf, VB2_BUF_STATE_DONE);
				} while (0);

				dprintk(4, "q->bufs[%d]->vbb.vb2_buf %p, vb2_queue %p, counter %d\n",
					i, &camsv_m->bufs[i]->vbb.vb2_buf,  camsv_m->bufs[i]->vbb.vb2_buf.vb2_queue,
					camsv_m->bufs_queued.counter);

				atomic_inc(&camsv_m->frame_sequence);
				atomic_dec(&camsv_m->bufs_queued);
				camsv_m->bufs[i] = NULL;
			}
			list_del(&bufs->queue);
			bufs = list_first_entry(capture, struct camsv_buffer, queue);
			dprintk(4, "next bufs %p\n", bufs);
		}
		for (i = 0; i < CAMSV_MAX_BUFFERS; i++) {
			if (camsv_m->bufs[i]) {
				dprintk(3, "list q->bufs[%d]->vbb.vb2_buf %p, vb2_queue %p, counter %d\n",
					i, &camsv_m->bufs[i]->vbb.vb2_buf,  camsv_m->bufs[i]->vbb.vb2_buf.vb2_queue,
					camsv_m->bufs_queued.counter);
			}
		}
	}

}

static void camsv_queue_event_sof(struct camsv_Module *camsv_m)
{
	unsigned long long  sec = 0;
	unsigned long       usec = 0;
	struct v4l2_event event = {
		.type = V4L2_EVENT_FRAME_SYNC,
		.u.frame_sync.frame_sequence =
			atomic_read(&camsv_m->frame_sequence),
	};

	sec = cpu_clock(0);	/* ns */
	do_div(sec, 1000);	/* usec */
	usec = do_div(sec, 1000000);	/* sec and usec */
	event.timestamp.tv_sec = sec;
	event.timestamp.tv_nsec = usec;
	dprintk(3, "time %lld.%ld\n", sec, usec);
	v4l2_event_queue(camsv_m->subdev.devnode, &event);
}

/*
 * camsv_find_format - lookup color format by fourcc or/and media bus code
 * @pixelformat: fourcc to match, ignored if null
 * @mbus_code: media bus code to match, ignored if null
 */
static const struct camsv_fmt *camsv_find_format(const u32 *pixelformat,
						const u32 *mbus_code)
{
	unsigned int i;

	for (i = 0; i < NUM_FORMATS; i++) {
		if (pixelformat && *pixelformat != camsv_formats[i].fourcc)
			continue;
		if (mbus_code && *mbus_code != camsv_formats[i].mbus_code)
			continue;

		return &camsv_formats[i];
	}

	return NULL;
}

static void *camsv_vb2_get_userptr(struct device *dev,
	unsigned long vaddr, unsigned long size, enum dma_data_direction dma_dir,
	unsigned long dma_attrs)
{
	struct camsv_vb2_pridata *priv;

	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return ERR_PTR(-ENOMEM);
	priv->vaddr = (void *)vaddr;
	priv->size = size;
	priv->dev = dev;
	dprintk(3, "%s vaddr %p, size %ld\n", __func__, priv->vaddr, size);
	return priv;
}

static void camsv_vb2_put_userptr(void *buf_priv)
{
	struct camsv_vb2_pridata *priv = buf_priv;

	dprintk(3, "%s vaddr %p, size %ld\n", __func__, priv->vaddr, priv->size);
	kzfree(buf_priv);
}

static inline u32 camsv_bytesperline(const unsigned int width)
{
	return DIV_ROUND_UP(width, 16) * 16;
}

static void camsv_vb2_return_all_buffers(struct camsv_Module *camsv_m,
					enum vb2_buffer_state state)
{
	unsigned int i;

	for (i = 0; i < CAMSV_MAX_BUFFERS; i++) {
		if (camsv_m->bufs[i]) {

			dprintk(3, "camsv_m %p, q->bufs[%d]->vbb.vb2_buf %p, vb2_queue %p, state %d, counter %d\n",
				camsv_m, i, &camsv_m->bufs[i]->vbb.vb2_buf,
				camsv_m->bufs[i]->vbb.vb2_buf.vb2_queue,
				camsv_m->bufs[i]->vbb.vb2_buf.state, camsv_m->bufs_queued.counter);

			if (camsv_m->bufs[i]->vbb.vb2_buf.state != VB2_BUF_STATE_DONE &&
				camsv_m->bufs[i]->vbb.vb2_buf.state != VB2_BUF_STATE_DEQUEUED) {
				if (camsv_m->bufs_queued.counter > 0)
					atomic_dec(&camsv_m->bufs_queued);
				vb2_buffer_done(&camsv_m->bufs[i]->vbb.vb2_buf, state);
			}
		}
	}
}

/* Called after each buffer is allocated */
static int camsv_vb2_buf_init(struct vb2_buffer *vb)
{
	struct camsv_device *camsv = vb2_get_drv_priv(vb->vb2_queue);
	unsigned int length = vb->planes[0].length;
	unsigned int pages = DIV_ROUND_UP(length, CAMSV_PAGE_SIZE);
	int lops  = DIV_ROUND_UP(pages + 1, CAMSV_PAGE_SIZE / sizeof(u32));
	int i = 0;

	dprintk(3, "%s &camsv->camsv_module[0] %p, u4HwModule %d,  %d, length %d, lops %d\n",
	__func__, &camsv->camsv_module[0],
	camsv->camsv_module[0].camsv_port_input.u4HwModule,
	camsv->camsv_module[0].camsv_port_output.u4HwModule,
	length, lops);

	for (i = 0; i < CAMSV_MAX_MODULES; i++) {
		dprintk(3, "i %d, u4HwModule %d %d\n",
			i, camsv->camsv_module[i].camsv_port_input.u4HwModule,
			camsv->camsv_module[i].camsv_port_output.u4HwModule);
	}

	return 0;
}

static void camsv_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct camsv_device *camsv = vb2_get_drv_priv(vb->vb2_queue);
	struct camsv_Module *camsv_m = vb2q_to_camsv_module(vb->vb2_queue);
	struct camsv_buffer *b =
		container_of(vb, struct camsv_buffer, vbb.vb2_buf);
	unsigned long flags;
	unsigned int i, j, next = camsv_m->bufs_next;
	int bufs_queued = atomic_inc_return(&camsv_m->bufs_queued);
	MUINT32 _sof_idx = 0;
	struct CAMSV_BUF_CTRL camsv_buf_ctl = {0};
	unsigned int regVal;
	MUINT32 _reg_time_stamp;

	dprintk(3, "queue buffer %d, %p, u4HwModule %d, u4HwModule %d, next %d\n",
		vb->index, &camsv->camsv_module[0], camsv_m->camsv_port_input.u4HwModule,
		camsv_m->camsv_port_output.u4HwModule, next);
	dprintk(3, " %p, u4HwModule %d, bufs_queued %d\n",
		camsv_m, camsv_m->camsv_port_input.u4HwModule, bufs_queued);
	dprintk(3, "state %d, %d, %d, %d, %d, %d userptr %lx\n",
		vb->state, vb->type, vb->memory,
		vb->num_planes, vb->planes[0].bytesused, vb->planes[0].length,
		vb->planes[0].m.userptr);
	dprintk(3, "b %p, %p, discard %d, offset %d, bufnum %d\n", b, &camsv_m->bufs[0],
		b->discard, b->offset, b->bufnum);

	for (i = 0; i < CAMSV_MAX_MODULES; i++) {
		dprintk(3, "i %d, u4HwModule %d %d\n",
			i, camsv->camsv_module[i].camsv_port_input.u4HwModule,
			camsv->camsv_module[i].camsv_port_output.u4HwModule);
	}

	local_irq_save(flags);

	//ISP_GET_CUR_SOF
	_sof_idx = sof_count[ISP_IRQ_TYPE_INT_CAMSV_0_ST];
	dprintk(3, "_sof_idx %d\n", _sof_idx);

	////fbc reg dbg log
	camsv_buf_ctl.m_hwModule = camsv_m->camsv_port_input.u4HwModule;// ISP_CAMSV0_IDX;
	BUF_CTRL_CAMSV_IMGO_FBC_STATUS(camsv_buf_ctl);

	// CamsvIOPipe not support replacemode
	// enque to hw directly
	regVal = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(camsv_buf_ctl.m_hwModule));//[15]FBC_EN = 1?
	if (((regVal & 0x00008000)>>15) != 1)
		dprintk(3, "can't enque before enabe fbc, regVal %x\n", regVal);
	//enque buf pa
	ISP_WR32(CAMSV_REG_FBC_IMGO_ENQ_ADDR(camsv_buf_ctl.m_hwModule), vb->planes[0].m.userptr);
	//enque buf header pa
	ISP_WR32(CAMSV_REG_IMGO_FH_BASE_ADDR(camsv_buf_ctl.m_hwModule), vb->planes[1].m.userptr);

	regVal = ISP_RD32(CAMSV_REG_IMGO_FBC(camsv_buf_ctl.m_hwModule));
	ISP_WR32(CAMSV_REG_IMGO_FBC(camsv_buf_ctl.m_hwModule), (regVal)|(0x1));/*[0]RCNT_INC = 1*/

	_reg_time_stamp = ISP_RD32(CAMSV_REG_TG_TIME_STAMP(camsv_buf_ctl.m_hwModule));
	dprintk(3, "PA(0x%lx_0x%lx),FH_VA(%lx),size(0x%x),enque_sof(%d),reg_timestmp(%d)\n",
		vb->planes[0].m.userptr,
		vb->planes[1].m.userptr,
		vb->planes[2].m.userptr,
		vb->planes[0].length,
		_sof_idx,
		_reg_time_stamp);

	for (i = 0; i < CAMSV_MAX_BUFFERS; i++) {

		if (!camsv_m->bufs[next]) {
			dprintk(3, " b %p, queue %p list next %p, prev %p\n",
				b, &b->queue, b->queue.next, b->queue.prev);

			list_add_tail(&b->queue, &camsv_m->capture);
			camsv_m->bufs[next] = b;
			local_irq_restore(flags);
			camsv_m->bufs_next = (next + 1) % CAMSV_MAX_BUFFERS;
			for (j = 0; j < vb->num_planes; j++) {
				vb2_set_plane_payload(vb, i,
					camsv_m->format.plane_fmt[j].sizeimage);
				dprintk(3, "update at %i , sizeimage %d\n",
					j, camsv_m->format.plane_fmt[j].sizeimage);
			}
			dprintk(3, "queue at %i\n", next);
			return;
		}

		dprintk(3, "warning entry %i was full!\n", next);
		next = (next + 1) % CAMSV_MAX_BUFFERS;
	}

	local_irq_restore(flags);
	dprintk(3, "error: all camsv entries were full!\n");
	atomic_dec(&camsv_m->bufs_queued);
	vb2_buffer_done(vb, VB2_BUF_STATE_ERROR);
}

static int camsv_vb2_queue_setup(struct vb2_queue *vq,
				unsigned int *num_buffers,
				unsigned int *num_planes,
				unsigned int sizes[], struct device *alloc_devs[])
{
	struct camsv_device *camsv = vb2_get_drv_priv(vq);
	struct camsv_Module *camsv_m = vb2q_to_camsv_module(vq);
	unsigned int i, j;

	dprintk(3, "vb2_queue %p (%p, %p) sizeimage %d, num_planes %d, num_buffers %d\n",
		camsv_m, vq, &camsv_m->vbq, camsv_m->format.plane_fmt[0].sizeimage,
		camsv_m->format.num_planes, *num_buffers);

	dprintk(3, "camsv sizeimage %d, num_planes %d, num_buffers %d, u4HwModule %d\n",
		camsv->camsv_module[0].format.plane_fmt[0].sizeimage,
		camsv->camsv_module[0].format.num_planes, *num_buffers,
		camsv_m->camsv_port_input.u4HwModule);

	for (i = 0; i < CAMSV_MAX_MODULES; i++) {
		dprintk(3, "i %d, u4HwModule %d %d\n",
			i, camsv->camsv_module[i].camsv_port_input.u4HwModule,
			camsv->camsv_module[i].camsv_port_output.u4HwModule);

	}

	//*num_planes = q->format[0].num_planes;
	*num_planes = camsv_m->format.num_planes;

	for (i = 0; i < *num_planes; ++i) {

		dprintk(3, "i %d camsv sizeimage %d, num_planes %d, width %d ",
			i, camsv_m->format.plane_fmt[0].sizeimage, camsv_m->format.num_planes,
			camsv_m->format.width);
		dprintk(3, "pixelformat %x, format-ptr %p\n",
			camsv_m->format.pixelformat, &camsv_m->format);

		for (j = 0; j < CAMSV_MAX_MODULES; ++j) {
			dprintk(3, "%d, sizeimage %d, num_planes %d, width %d\n",
				j, camsv_m->format.plane_fmt[0].sizeimage, camsv_m->format.num_planes,
				camsv_m->format.width);
		}

		if (i == VIDEO_MAX_PLANES) {
			*num_planes = 1;
			break;
		}

		sizes[i] = camsv_m->format.plane_fmt[0].sizeimage;
	}

	*num_buffers = clamp_val(*num_buffers, 1, CAMSV_MAX_BUFFERS);

	/* Initialize buffer queue */
	for (i = 0; i < CAMSV_MAX_BUFFERS; i++)
		camsv_m->bufs[i] = NULL;

	atomic_set(&camsv_m->bufs_queued, 0);
	camsv_m->bufs_first = 0;
	camsv_m->bufs_next = 0;
	dprintk(3, "sizes %d, %x, num_buffers %d\n", sizes[0], sizes[0], *num_buffers);
	return 0;
}


/* Called when each buffer is freed */
static void camsv_vb2_buf_cleanup(struct vb2_buffer *vb)
{
	unsigned int length = vb->planes[0].length;
	int lops = DIV_ROUND_UP(DIV_ROUND_UP(length, CAMSV_PAGE_SIZE),
				CAMSV_PAGE_SIZE / sizeof(u32));
	dprintk(3, "%s length %d, lops %d\n", __func__, length, lops);
}

static int camsv_vb2_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct camsv_device *camsv = vb2_get_drv_priv(vq);
	struct camsv_Module *camsv_m = vb2q_to_camsv_module(vq);
	int r;
	struct CAMSV_TOP_CTRL camsv_top_cfg;

	dprintk(3, "%s %d, q %p, u4HwModule %d, %d\n",
		__func__, camsv->streaming, camsv_m, camsv_m->camsv_port_input.u4HwModule,
		camsv_m->camsv_port_output.u4HwModule);

	camsv->cur_module = camsv_m;
	atomic_set(&camsv_m->frame_sequence, 0);

	camsv_top_cfg.m_hwModule = camsv_m->camsv_port_input.u4HwModule;
	r = CAMSV_TOP_CTRL_enable(camsv_top_cfg);
	if (r)
		goto fail_camsv_subdev;

	camsv->streaming = true;
	return 0;

fail_camsv_subdev:
	dev_dbg(camsv->dev, "failed to start streaming (%d)\n", r);
	camsv_vb2_return_all_buffers(camsv_m, VB2_BUF_STATE_QUEUED);

	return r;
}

static void camsv_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct camsv_device *camsv = vb2_get_drv_priv(vq);
	struct camsv_Module *camsv_m = vb2q_to_camsv_module(vq);

	int r;
	struct CAMSV_TOP_CTRL camsv_top_cfg;
	struct CAMSV_BUF_CTRL camsv_buf_ctl;
	struct IspDMACfg dma_cfg;
	struct CAMSV_TG_CTRL camsv_tg_cfg;

	dprintk(3, "%s streaming %d, vbq(%p), u4HwModule %d\n",
		__func__, camsv->streaming, &camsv_m->vbq,
		camsv_m->camsv_port_input.u4HwModule);

	camsv_vb2_return_all_buffers(camsv_m, VB2_BUF_STATE_ERROR);

	camsv_top_cfg.m_hwModule = camsv_m->camsv_port_input.u4HwModule;
	camsv_top_cfg.bForce = MFALSE;
	camsv_buf_ctl.m_hwModule = camsv_m->camsv_port_input.u4HwModule;
	dma_cfg.m_hwModule = camsv_m->camsv_port_input.u4HwModule;
	camsv_tg_cfg.m_hwModule = camsv_m->camsv_port_input.u4HwModule;

	r = CAMSV_TOP_CTRL_disable(camsv, camsv_top_cfg);
	dprintk(3, "CAMSV_TOP_CTRL_disable return: %d\n", r);

	r = CAMSV_BUF_CTRL_disable(camsv_buf_ctl);
	dprintk(3, "CAMSV_BUF_CTRL_disable return: %d\n", r);

	r = DMAO_CAMSV_disable(dma_cfg);
	dprintk(3, "DMAO_CAMSV_disable return: %d\n", r);

	CAMSV_TG_CTRL_disable(camsv_tg_cfg);

	camsv->streaming = false;

}


/**************** V4L2 interface ****************/

static int camsv_v4l2_querycap(struct file *file, void *fh,
			      struct v4l2_capability *cap)
{
	struct camsv_device *camsv = video_drvdata(file);

	strlcpy(cap->driver, CAMSV_NAME, sizeof(cap->driver));
	strlcpy(cap->card, CAMSV_DEVICE_NAME, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "CAMSV:%s", dev_name(camsv->dev));
	cap->device_caps = V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	dprintk(3, "%s bus_info %s, version %d\n", __func__, cap->bus_info, cap->version);

	return 0;
}

static int camsv_v4l2_enum_fmt(struct file *file, void *fh,
			      struct v4l2_fmtdesc *f)
{
	if (f->index >= NUM_FORMATS)
		return -EINVAL;

	f->pixelformat = camsv_formats[f->index].fourcc;
	return 0;
}

static int camsv_v4l2_g_fmt(struct file *file, void *fh, struct v4l2_format *f)
{
	struct camsv_device *camsv = video_get_drvdata(video_devdata(file));
	struct camsv_Module *camsv_m = videodev_to_camsv_module(video_devdata(file));

	dprintk(3, "%s num_planes %d, userCount %d, module %d\n",
		__func__, camsv_m->format.num_planes, camsv->userCount, camsv_m->camsv_port_input.u4HwModule);

	f->fmt.pix_mp = camsv_m->format;

	return 0;
}

static int camsv_v4l2_try_fmt(struct file *file, void *fh, struct v4l2_format *f)
{
	const struct camsv_fmt *fmt;
	struct v4l2_pix_format_mplane *mpix = &f->fmt.pix_mp;

	dprintk(3, "%s num_planes %d\n", __func__, mpix->num_planes);
	fmt = camsv_find_format(&mpix->pixelformat, NULL);
	if (!fmt)
		fmt = &camsv_formats[0];
	/* Only supports up to 4224x3136 */
	if (mpix->width > CAMSV_IMAGE_MAX_WIDTH)
		mpix->width = CAMSV_IMAGE_MAX_WIDTH;
	if (mpix->height > CAMSV_IMAGE_MAX_LENGTH)
		mpix->height = CAMSV_IMAGE_MAX_LENGTH;

	mpix->num_planes = 2;
	mpix->pixelformat = fmt->fourcc;
	mpix->colorspace = V4L2_COLORSPACE_RAW;
	mpix->field = V4L2_FIELD_NONE;
	memset(mpix->reserved, 0, sizeof(mpix->reserved));
	mpix->plane_fmt[0].bytesperline = camsv_bytesperline(mpix->width);
	mpix->plane_fmt[0].sizeimage = mpix->plane_fmt[0].bytesperline *
							mpix->height;
	memset(mpix->plane_fmt[0].reserved, 0,
	       sizeof(mpix->plane_fmt[0].reserved));

	mpix->plane_fmt[1].bytesperline = camsv_bytesperline(mpix->width);
	mpix->plane_fmt[1].sizeimage = mpix->plane_fmt[1].bytesperline *
							mpix->height;
	memset(mpix->plane_fmt[1].reserved, 0,
	       sizeof(mpix->plane_fmt[1].reserved));


	/* use default */
	mpix->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	mpix->quantization = V4L2_QUANTIZATION_DEFAULT;
	mpix->xfer_func = V4L2_XFER_FUNC_DEFAULT;
	dprintk(3, "0 bytesperline %d, sizeimage %d\n", mpix->plane_fmt[0].bytesperline, mpix->plane_fmt[0].sizeimage);
	dprintk(3, "1 bytesperline %d, sizeimage %d\n", mpix->plane_fmt[1].bytesperline, mpix->plane_fmt[1].sizeimage);
	return 0;
}

static int camsv_v4l2_s_fmt(struct file *file, void *fh, struct v4l2_format *f)
{
	struct camsv_device *camsv = video_get_drvdata(video_devdata(file));
	struct camsv_Module *camsv_m = videodev_to_camsv_module(video_devdata(file));

	camsv_v4l2_try_fmt(file, fh, f);

	dprintk(3, "camsv_module %p, fh %p, userCount %d, u4HwModule %d\n",
		camsv_m, fh, camsv->userCount, camsv_m->camsv_port_input.u4HwModule);

	dprintk(3, "1 bytesperline %d, sizeimage %d\n",
		camsv_m->format.plane_fmt[0].bytesperline, camsv_m->format.plane_fmt[0].sizeimage);

	camsv_m->format = f->fmt.pix_mp;

	dprintk(3, "2 addr %p, bytesperline %d, sizeimage %d\n",
		&camsv_m->format, camsv_m->format.plane_fmt[0].bytesperline, camsv_m->format.plane_fmt[0].sizeimage);

	return 0;
}

static int camsv_subdev_subscribe_event(struct v4l2_subdev *sd,
				       struct v4l2_fh *fh,
				       struct v4l2_event_subscription *sub)
{

	dprintk(3, "%s type %d, id %d\n",
		__func__, sub->type, sub->id);

	if (sub->type != V4L2_EVENT_FRAME_SYNC)
		return -EINVAL;

	/* Line number. For now only zero accepted. */
	if (sub->id != 0)
		return -EINVAL;

	return v4l2_event_subscribe(fh, sub, 0, NULL);
}

/*
 * camsv_subdev_get_fmt - Handle get format by pads subdev method
 * @sd : pointer to v4l2 subdev structure
 * @cfg: V4L2 subdev pad config
 * @fmt: pointer to v4l2 subdev format structure
 * return -EINVAL or zero on success
 */
static int camsv_subdev_get_fmt(struct v4l2_subdev *sd,
				struct v4l2_subdev_pad_config *cfg,
				struct v4l2_subdev_format *fmt)
{
	struct camsv_Module *camsv_m = container_of(sd, struct camsv_Module, subdev);

	fmt->format = camsv_m->subdev_fmt;

	return 0;
}

/*
 * camsv_subdev_set_fmt - Handle set format by pads subdev method
 * @sd : pointer to v4l2 subdev structure
 * @cfg: V4L2 subdev pad config
 * @fmt: pointer to v4l2 subdev format structure
 * return -EINVAL or zero on success
 */
static int camsv_subdev_set_fmt(struct v4l2_subdev *sd,
			       struct v4l2_subdev_pad_config *cfg,
			       struct v4l2_subdev_format *fmt)
{
	struct camsv_Module *camsv_m = container_of(sd, struct camsv_Module, subdev);

	dev_dbg(NULL, "%s pad %d\n", __func__, fmt->pad);
	/*
	 * Only allow setting sink pad format;
	 * source always propagates from sink
	 */
	if (fmt->pad == CAMSV_PAD_SOURCE)
		return camsv_subdev_get_fmt(sd, cfg, fmt);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {

	} else {
		/* It's the sink, allow changing frame size */
		camsv_m->subdev_fmt.width = fmt->format.width;
		camsv_m->subdev_fmt.height = fmt->format.height;
		camsv_m->subdev_fmt.code = fmt->format.code;
		fmt->format = camsv_m->subdev_fmt;
	}

	return 0;
}

static int camsv_subdev_enum_mbus_code(struct v4l2_subdev *sd,
				      struct v4l2_subdev_pad_config *cfg,
				      struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= NUM_FORMATS)
		return -EINVAL;

	code->code = camsv_formats[code->index].mbus_code;

	return 0;
}

static MUINT32 camsv_SrcFmtToHwVal_TG(struct CAMSV_PORT_INFO *pCfg)
{
	enum EImageFormat imgFmt = (enum EImageFormat)pCfg->eImgFmt;

	dprintk(3, "imgFmt(%x)\n", imgFmt);
	switch (imgFmt) {
	case eImgFmt_BAYER8: return TG_FMT_RAW8;
		break;
	case eImgFmt_BAYER10:return TG_FMT_RAW10;
		break;
	case eImgFmt_BAYER12:return TG_FMT_RAW12;
		break;
	case eImgFmt_BAYER14:return TG_FMT_RAW14;
		break;
	case eImgFmt_YUY2:
	case eImgFmt_UYVY:
	case eImgFmt_YVYU:
	case eImgFmt_VYUY:
		return TG_FMT_YUV422;
	default:
		LOG_DBG("eImgFmt:[%x] NOT Support\n", imgFmt);
		return -1;
	}
	return -1;
}


static MUINT32 camsv_SrcFmtToHwVal_TG_SW(struct CAMSV_PORT_INFO *pCfg)
{
	enum EImageFormat imgFmt = (enum EImageFormat)pCfg->eImgFmt;

	dprintk(3, "imgFmt(%x)\n", imgFmt);
	switch (imgFmt) {
	case eImgFmt_BAYER8:
	case eImgFmt_BAYER10:
	case eImgFmt_BAYER12:
	case eImgFmt_BAYER14:
		return TG_SW_UYVY; // 0
	case eImgFmt_YUY2:
		return TG_SW_YUYV;
	case eImgFmt_UYVY:
		return TG_SW_UYVY;
	case eImgFmt_YVYU:
		return TG_SW_YVYU;
	case eImgFmt_VYUY:
		return TG_SW_VYUY;
	default:
		LOG_DBG("eImgFmt:[%x] NOT Support\n", imgFmt);
		return -1;
	}
	return -1;
}

//return HW register format
static MUINT32 camsv_getOutPxlByteNFmt(struct CAMSV_PORT_INFO *pCfg)
{

	enum EImageFormat imgFmt = (enum EImageFormat)pCfg->eImgFmt;
	MINT32 *pPixel_byte = &pCfg->pixel_byte_imgo;
	MINT32 *pFmt = &pCfg->imgo_fmt;

	dprintk(3, "imgFmt(%x)\n", imgFmt);
	/**/
	if (pPixel_byte == NULL) {
		LOG_INF("ERROR:NULL pPixel_byte\n");
		return -1;
	}

	/**/
	switch (imgFmt) {
	case eImgFmt_BAYER8:          //= 0x0001,   //Bayer format, 8-bit
		*pPixel_byte = 1 << CAM_ISP_PIXEL_BYTE_FP;
		*pFmt = IMGO_FMT_RAW8;
		break;
	case eImgFmt_FG_BAYER8:
		*pPixel_byte = 1 << CAM_ISP_PIXEL_BYTE_FP;
		*pFmt = RRZO_FMT_RAW8;
		break;
	case eImgFmt_BAYER10:         //= 0x0002,   //Bayer format, 10-bit
		*pPixel_byte = (5 << CAM_ISP_PIXEL_BYTE_FP) >> 2; // 4 pixels-> 5 bytes, 1.25
		*pFmt = IMGO_FMT_RAW10;
		break;
	case eImgFmt_FG_BAYER10:
		*pPixel_byte = (5 << CAM_ISP_PIXEL_BYTE_FP) >> 2; // 4 pixels-> 5 bytes, 1.25
		*pFmt = RRZO_FMT_RAW10;
		break;
	case eImgFmt_BAYER12:         //= 0x0004,   //Bayer format, 12-bit
		*pPixel_byte = (3 << CAM_ISP_PIXEL_BYTE_FP) >> 1; // 2 pixels-> 3 bytes, 1.5
		*pFmt = IMGO_FMT_RAW12;
		break;
	case eImgFmt_FG_BAYER12:
		*pPixel_byte = (3 << CAM_ISP_PIXEL_BYTE_FP) >> 1; // 2 pixels-> 3 bytes, 1.5
		*pFmt = RRZO_FMT_RAW12;
		break;
	case eImgFmt_BAYER14:         //= 0x0008,   //Bayer format, 14-bit
		*pPixel_byte = (7 << CAM_ISP_PIXEL_BYTE_FP) >> 2; // 2 pixels-> 3 bytes, 1.5
		*pFmt = IMGO_FMT_RAW14;
		break;
	case eImgFmt_FG_BAYER14:         //= 0x0008,   //Bayer format, 14-bit
		*pPixel_byte = (7 << CAM_ISP_PIXEL_BYTE_FP) >> 2; // 2 pixels-> 3 bytes, 1.5
		*pFmt = RRZO_FMT_RAW14;
		break;
	case eImgFmt_YUY2:            //= 0x0100,   //422 format, 1 plane (YUYV)
	case eImgFmt_UYVY:            //= 0x0200,   //422 format, 1 plane (UYVY)
	case eImgFmt_YVYU:            //= 0x080000,   //422 format, 1 plane (YVYU)
	case eImgFmt_VYUY:            //= 0x100000,   //422 format, 1 plane (VYUY)
		*pPixel_byte = 2 << CAM_ISP_PIXEL_BYTE_FP;
		*pFmt = IMGO_FMT_YUV422_1P;
		break;
	default:
		LOG_DBG("eImgFmt:[%x]NOT Support\n", imgFmt);
		return -1;
	}
	dprintk(3, "input imgFmt(0x%x),output fmt:0x%x,*pPixel_byte(%d)\n", imgFmt, *pFmt, *pPixel_byte);
	return 0;
}

bool camsv_configDmaPort(struct CAMSV_PORT_INFO *portInfo,
	struct IspDMACfg *a_dma, MUINT32 pixel_Byte, MUINT32 swap, enum E_BufPlaneID planeNum)
{
	a_dma->memBuf.size        = portInfo->u4BufSize[planeNum];
	a_dma->memBuf.base_vAddr  = portInfo->u4BufVA[planeNum];
	a_dma->memBuf.base_pAddr  = portInfo->u4BufPA[planeNum];
	//
	a_dma->memBuf.alignment  = 0;
	a_dma->pixel_byte        = pixel_Byte;
	//original dimension  unit:PIXEL
	a_dma->size.w            = portInfo->u4ImgWidth;
	a_dma->size.h            = portInfo->u4ImgHeight;
	//input stride unit:PIXEL
	a_dma->size.stride       =  portInfo->u4Stride[planeNum];

	//dma port capbility
	a_dma->capbility = portInfo->capbility;
	//input xsize unit:byte

	a_dma->size.xsize        =  portInfo->u4ImgWidth;
	//
	//
	if (a_dma->size.stride < a_dma->size.w &&  planeNum == ePlane_1st)
		LOG_ERR("[Error]:stride size(%lu) < image width(%lu) byte size", a_dma->size.stride, a_dma->size.w);
	//
	a_dma->crop.x            = portInfo->crop1.x;
	a_dma->crop.floatX       = 0;//portInfo->crop1.floatX;
	a_dma->crop.y            = portInfo->crop1.y;
	a_dma->crop.floatY       = 0;//portInfo->crop1.floatY;
	a_dma->crop.w            = portInfo->crop1.w;
	a_dma->crop.h            = portInfo->crop1.h;
	//
	a_dma->swap = swap;
	//
	a_dma->memBuf.ofst_addr = 0;//offset at isp function
	//

	switch (portInfo->eImgFmt) {
	case eImgFmt_YUY2:      //= 0x0100,   //422 format, 1 plane (YUYV)
		a_dma->format_en = 1;
		a_dma->format = 1;
		a_dma->bus_size_en = 1;
		a_dma->bus_size = 1;
		a_dma->swap = 1;
		break;
	case eImgFmt_UYVY:      //= 0x0200,   //422 format, 1 plane (UYVY)
		a_dma->format_en = 1;
		a_dma->format = 1;
		a_dma->bus_size_en = 1;
		a_dma->bus_size = 1;
		a_dma->swap = 0;
		break;
	case eImgFmt_YVYU:      //= 0x00002000,   //422 format, 1 plane (YVYU)
		a_dma->format_en = 1;
		a_dma->format = 1;
		a_dma->bus_size_en = 1;
		a_dma->bus_size = 1;
		a_dma->swap = 3;
		break;
	case eImgFmt_VYUY:      //= 0x00004000,   //422 format, 1 plane (VYUY)
		a_dma->format_en = 1;
		a_dma->format = 1;
		a_dma->bus_size_en = 1;
		a_dma->bus_size = 1;
		a_dma->swap = 2;
		break;
	case eImgFmt_RGB565:    //= 0x0400,   //RGB 565 (16-bit), 1 plane
		//a_dma->format_en=1;
		//a_dma->format=2;
		//a_dma->bus_size_en=1;
		//a_dma->bus_size=1;
		//break;
	case eImgFmt_RGB888:    //= 0x0800,   //RGB 888 (24-bit), 1 plane
		//a_dma->format_en=1;
		//a_dma->format=2;
		//a_dma->bus_size_en=1;
		//a_dma->bus_size=2;
		//break;
	case eImgFmt_ARGB8888:   //= 0x1000,   //ARGB (32-bit), 1 plane
		//a_dma->format_en=1;
		//a_dma->format=2;
		//a_dma->bus_size_en=1;
		//a_dma->bus_size=3;
		//break;
	case eImgFmt_YV16:      //422 format, 3 plane
	case eImgFmt_NV16:      //422 format, 2 plane
		LOG_ERR("NOT support this format(0x%x) in cam\n", portInfo->eImgFmt);
		break;
	case eImgFmt_BAYER8:    /*!< Bayer format, 8-bit */
	case eImgFmt_BAYER10:   /*!< Bayer format, 10-bit */
	case eImgFmt_BAYER12:   /*!< Bayer format, 12-bit */
	case eImgFmt_BAYER14:   /*!< Bayer format, 14-bit */
		a_dma->format_en = 0;
		a_dma->bus_size_en = 0;
		a_dma->format = 0;
		a_dma->bus_size = 1;
		break;
	case eImgFmt_NV21:      //= 0x00000100,   //420 format, 2 plane (VU)
	case eImgFmt_NV12:      //= 0x00000040,   //420 format, 2 plane (UV)
	case eImgFmt_YV12:      //= 0x00000800,   //420 format, 3 plane (YVU)
	case eImgFmt_I420:      //= 0x00000400,   //420 format, 3 plane(YUV)
	default:
		a_dma->format_en = 0;
		a_dma->bus_size_en = 0;
		a_dma->format = 0;
		a_dma->bus_size = 0;
		break;
	}

	return MTRUE;
}

static void camsv_config(struct camsv_device *camsv_d)
{
	static unsigned int camsys_qos;
	bool mWakelock = camsv_d->wakelock;
	MUINT32 dfs_ctrl = camsv_d->dfs_ctrl;
#ifndef CAMSV_V4L2
	int i;
#endif

	/* ISP_WAKELOCK_CTRL, true */
	if (mWakelock == 1) {       /* Enable     wakelock */
		if (g_WaitLockCt) {
			g_WaitLockCt++;
			LOG_DBG("add wakelock cnt(%d)\n", g_WaitLockCt);
		} else {
#ifdef CONFIG_PM_WAKELOCKS
			__pm_stay_awake(&isp_wake_lock);
#else
			wake_lock(&isp_wake_lock);
#endif
			g_WaitLockCt++;
			LOG_DBG("wakelock enable!! cnt(%d)\n", g_WaitLockCt);
		}
	} else {        /* Disable wakelock */
		if (g_WaitLockCt)
			g_WaitLockCt--;

		if (g_WaitLockCt)
			LOG_DBG("subtract wakelock cnt(%d)\n", g_WaitLockCt);
		else {
#ifdef CONFIG_PM_WAKELOCKS
			__pm_relax(&isp_wake_lock);
#else
			wake_unlock(&isp_wake_lock);
#endif
			LOG_DBG("wakelock disable!! cnt(%d)\n", g_WaitLockCt);
		}
	}
	dprintk(3, "mWakelock %d, g_WaitLockCt %d\n", mWakelock, g_WaitLockCt);

	/* ISP_DFS_CTRL, true */
	if (dfs_ctrl == MTRUE) {
		if (++camsys_qos == 1)
			LOG_DBG("CAMSYS PMQoS turn on\n");
	} else {
		if (--camsys_qos == 0)
			LOG_DBG("CAMSYS PMQoS turn off\n");
	}
	dprintk(1, "camsys_qos %d, dfs %d\n", camsys_qos, dfs_ctrl);

#ifndef CAMSV_V4L2
	if ((mWakelock == MTRUE) && (dfs_ctrl == MTRUE)) {
		/* ISP_RESET_BY_HWMODULE, CAMA~CAMC */
		for (i = ISP_CAM_A_IDX; i <= ISP_CAM_C_IDX; i++)
			ISP_Reset(i);
	}
#endif

}

static int camsv_init(struct camsv_device *camsv,
			  struct CAMSV_PORTS_INFO *cfg)
{
	struct camsv_Module *camsv_m;
	struct CAMSV_PORTS_INFO *pCfg = cfg;
	struct CAMSV_PORT_INFO *pIntCfg;
	struct CAMSV_PORT_INFO *pOutCfg;
	struct CAMSV_TG_CTRL *m_TGCtrl;
	struct CAMSV_TOP_CTRL *m_TopCtrl;
	struct IspDMACfg *m_DmaImgo;
	struct CAMSV_BUF_CTRL *m_FbcImgo;
	struct CAMSV_TIMESTAMP *pTime;
	MINT32 InSrcFmt = -1;
	MINT32 InSrcTGSw = -1;
	MINT32 pixel_byte_imgo = -1;
	MUINT32 imgo_fmt = 0;
	MUINT32 ret = 0;
	int i = 0;

	if ((pCfg->camsv_inport_info[0].u4HwModule < ISP_CAMSV0_IDX) ||
		(pCfg->camsv_inport_info[0].u4HwModule >= ISP_DEV_NODE_NUM)) {
		LOG_ERR("unsupport camsv module index %d\n", pCfg->camsv_inport_info[0].u4HwModule);
		return MFALSE;
	}
	camsv_m = &camsv->camsv_module[pCfg->camsv_inport_info[0].u4HwModule-ISP_CAMSV0_IDX];
	m_TGCtrl = &camsv_m->camsv_TGCtrl;
	m_TopCtrl = &camsv_m->camsv_TopCtrl;
	m_DmaImgo = &camsv_m->camsv_DmaImgo;
	m_FbcImgo = &camsv_m->camsv_FbcImgo;
	pTime = &camsv_m->camsv_pTime;

	dprintk(3, "1 camsvq %p, camsv_port_input[0] %p, u4HwModule(%d, %d), pCfg(%d, %d)\n",
		camsv_m, &camsv_m->camsv_port_input,
		camsv_m->camsv_port_input.u4HwModule, camsv_m->camsv_port_output.u4HwModule,
		pCfg->camsv_inport_info[0].u4HwModule, pCfg->camsv_outport_info[0].u4HwModule);

	//get input and output port info, using module number
	pIntCfg = &camsv_m->camsv_port_input;
	pOutCfg = &camsv_m->camsv_port_output;

	//mapping in/out port info from user to kernel
	memcpy(pIntCfg, &pCfg->camsv_inport_info[0], sizeof(struct CAMSV_PORT_INFO));
	memcpy(pOutCfg, &pCfg->camsv_outport_info[0], sizeof(struct CAMSV_PORT_INFO));

	dprintk(3, "g_CamSVUserCt %d, pCfg(%d, %d)\n",
		g_CamSVUserCt, pIntCfg->u4HwModule, pOutCfg->u4HwModule);
	dprintk(3, "2 u4HwModule_%d_(%d, %d)\n",
		pCfg->camsv_inport_info[0].u4HwModule - ISP_CAMSV0_IDX,
		camsv_m->camsv_port_input.u4HwModule,
		camsv_m->camsv_port_output.u4HwModule);

	for (i = 0; i < CAMSV_MAX_MODULES; i++) {
		dprintk(3, "i %d, u4HwModule %d %d\n",
			i, camsv->camsv_module[i].camsv_port_input.u4HwModule,
			camsv->camsv_module[i].camsv_port_output.u4HwModule);
	}

	/* check user and usage counter*/
	if (!g_CamSVUserCt) {
		camsv->wakelock = true;
		camsv->dfs_ctrl = true;
		camsv_config(camsv);
	}

	camsv->userCount++;
	g_CamSVUserCt++;

	//input source
	InSrcFmt = camsv_SrcFmtToHwVal_TG(pIntCfg);
	InSrcTGSw = camsv_SrcFmtToHwVal_TG_SW(pIntCfg);

	//output port
	ret = camsv_getOutPxlByteNFmt(pOutCfg);
	if (ret)
		LOG_INF("camsv_getOutPxlByteNFmt fail\n");

	pixel_byte_imgo = pOutCfg->pixel_byte_imgo;
	imgo_fmt = pOutCfg->imgo_fmt;

	m_TopCtrl->m_hwModule = m_TGCtrl->m_hwModule = pIntCfg->u4HwModule;
	m_DmaImgo->m_hwModule = m_FbcImgo->m_hwModule = pIntCfg->u4HwModule;

	// Top ctrl setting
	//this->m_TopCtrl.m_pDrv = this->m_pIspDrvCamsv;

	//subsample
	m_TopCtrl->SubSample = pIntCfg->m_SubSample;

	// fmt sel
	m_TopCtrl->camsv_top_ctl.FMT_SEL.Raw = 0x00;
	m_TopCtrl->camsv_top_ctl.FMT_SEL.Bits.TG1_FMT = InSrcFmt;
	m_TopCtrl->camsv_top_ctl.FMT_SEL.Bits.TG1_SW = InSrcTGSw;
	m_TopCtrl->m_PixMode = m_TGCtrl->m_PixMode = m_DmaImgo->m_PixMode = pIntCfg->ePxlMode;


	dprintk(3, "FMT_SEL.Raw %x\n", m_TopCtrl->camsv_top_ctl.FMT_SEL.Raw);

	/// TG setting
	//m_TGCtrl.m_pDrv = this->m_pIspDrvCamsv;
	m_TGCtrl->m_SubSample = pIntCfg->m_SubSample;
	m_TGCtrl->m_continuous = MTRUE; //TG input support only continuous mode
	m_TGCtrl->m_Crop.x = pIntCfg->crop1.x;
	m_TGCtrl->m_Crop.y = pIntCfg->crop1.y;
	m_TGCtrl->m_Crop.w = pIntCfg->crop1.w;
	m_TGCtrl->m_Crop.h = pIntCfg->crop1.h;

	//assign timestamp clk rate
	pTime->m_hwModule = pIntCfg->u4HwModule;
	pTime->m_stmpMode = GLOBAL_MODE;
	pTime->m_TimeClk = pIntCfg->tTimeClk;
	CAM_TIMESTAMP_CAMSV_Enable(*pTime);
	CAM_TIMESTAMP_CAMSV_TimeStamp_SrcClk(*pTime);

	/// IMGO setting
	if (pOutCfg->crop1.floatX || pOutCfg->crop1.floatY)
		LOG_ERR("imgo support no floating-crop_start , replaced by 0\n");

	// use output dma crop
	camsv_configDmaPort(pOutCfg, m_DmaImgo, (MUINT32)pixel_byte_imgo, (MUINT32)false, ePlane_1st);
	//m_DmaImgo.m_pDrv = this->m_pIspDrvCamsv;
	m_DmaImgo->fmt_sel.Raw = m_TopCtrl->camsv_top_ctl.FMT_SEL.Raw;
	m_DmaImgo->m_fps = pOutCfg->tgFps;

	/// IMGO FBC setting
	//m_FbcImgo.m_pDrv = this->m_pIspDrvCamsv;
	m_FbcImgo->m_fps = pOutCfg->tgFps;
	m_FbcImgo->m_pTimeStamp = pTime;

	/// 1. TG config, enable
	/// 2. Top config
	/// 3. IMGO & FBC config, enable
	if (CAMSV_TG_CTRL_config(*m_TGCtrl) != 0) {
		LOG_ERR("CAMSV_TG_CTRL_config fail\n");
		return MFALSE;
	}

	if (CAMSV_TOP_CTRL_config(*m_TopCtrl) != 0) {
		LOG_ERR("CAMSV_TOP_CTRL_config fail\n");
		return MFALSE;
	}

	if (CAMSV_BUF_CTRL_config(m_FbcImgo) != 0) {
		LOG_ERR("CAMSV_BUF_CTRL_config fail\n");
		return MFALSE;
	}

	if (DMAO_CAMSV_config(*m_DmaImgo) != 0) {
		LOG_ERR("DMAO_CAMSV_config fail\n");
		return MFALSE;
	}

	CAMSV_TG_CTRL_enable(*m_TGCtrl);

	if (CAMSV_BUF_CTRL_enable(*m_FbcImgo) != 0) {
		LOG_ERR("CAMSV_BUF_CTRL_enable fail\n");
		return MFALSE;
	}

	if (DMAO_CAMSV_enable(*m_DmaImgo) != 0) {
		LOG_ERR("DMAO_CAMSV_enable fail\n");
		return MFALSE;
	}

	return 0;
}

static int camsv_uninit(struct camsv_device *camsv,
			  struct CAMSV_PORTS_INFO *cfg)
{
	struct camsv_Module *camsv_m;
	struct CAMSV_PORTS_INFO *pCfg = cfg;
	struct CAMSV_PORT_INFO *pIntCfg;
	struct CAMSV_PORT_INFO *pOutCfg;

	dprintk(1, "%s HwModule %d\n", __func__, pCfg->camsv_inport_info[0].u4HwModule);

	if ((pCfg->camsv_inport_info[0].u4HwModule < ISP_CAMSV0_IDX) ||
		(pCfg->camsv_inport_info[0].u4HwModule >= ISP_DEV_NODE_NUM)) {
		LOG_ERR("unsupport camsv module index %d\n", pCfg->camsv_inport_info[0].u4HwModule);
		return MFALSE;
	}
	camsv_m = &camsv->camsv_module[pCfg->camsv_inport_info[0].u4HwModule-ISP_CAMSV0_IDX];


	//reset module in/out port info
	//get input and output port info, using module number
	pIntCfg = &camsv_m->camsv_port_input;
	pOutCfg = &camsv_m->camsv_port_output;

	memset(pIntCfg, 0x0, sizeof(struct CAMSV_PORT_INFO));
	memset(pOutCfg, 0x0, sizeof(struct CAMSV_PORT_INFO));

	dprintk(3, "g_CamSVUserCt %d\n", g_CamSVUserCt);
	g_CamSVUserCt--;
	camsv->userCount--;
	/* check user and usage counter*/
	if (!g_CamSVUserCt) {
		camsv->wakelock = false;
		camsv->dfs_ctrl = false;
		camsv_config(camsv);
	}

	return 0;
}

static long camsv_v4l2_vidioc_default(struct file *file, void *fh, bool valid_prio, unsigned int cmd, void *arg)
{
	bool ret = MTRUE;
	struct camsv_device *camsv = video_get_drvdata(video_devdata(file));
	struct camsv_Module *camsv_m = videodev_to_camsv_module(video_devdata(file));

	dprintk(4, "camsv_m %p, g_CamSVUserCt %d, cmd %x, %lx\n",
		camsv_m, g_CamSVUserCt, cmd, ISP_CANMSV_INIT);
	dprintk(4, "sizeof camsv_buffer %td file_handle %p, valid_prio %d\n",
		sizeof(struct camsv_buffer), fh, valid_prio);

	switch (cmd) {
	case ISP_CANMSV_INIT:
		return camsv_init(camsv, arg);

	case ISP_CANMSV_UNINIT:
		return camsv_uninit(camsv, arg);

	case ISP_CANMSV_WAIT_IRQ:
	{
		ret = camsv_VF_WAIT_IRQ(camsv_m, arg);
		if (ret == MFALSE) {
			dprintk(4, "wait Irq fail\n");
			return -EFAULT;
		}
		return 0;
	}

	case ISP_CANMSV_SUSPEND:
	{
		ret = CAMSV_BUF_CTRL_suspend(camsv_m, arg);
		if (ret == MFALSE) {
			dprintk(4, "CANMSV_SUSPEND fail\n");
			return -EFAULT;
		}
		return 0;
	}

	case ISP_CANMSV_RESUME:
	{
		ret = CAMSV_BUF_CTRL_resume(camsv_m, arg);
		if (ret == MFALSE) {
			dprintk(4, "CANMSV_RESUME fail\n");
			return -EFAULT;
		}
		return 0;
	}

	default:
		return -ENOIOCTLCMD;
	}
}


static long camsv_ioctl(struct v4l2_subdev *sd, unsigned int cmd, void *arg)
{
	bool ret = MTRUE;
	struct camsv_device *camsv = v4l2_get_subdevdata(sd);
	struct camsv_Module *camsv_m = subdev_to_camsv_module(sd);

	dprintk(4, "camsv_m %p, g_CamSVUserCt %d, cmd %x, %lx\n",
		camsv_m, g_CamSVUserCt, cmd, ISP_CANMSV_INIT);
	dprintk(4, "sizeof CAMSV_PORTS_INFO %td, video_device %td, media_pad %td, vb2_queue %td\n",
		sizeof(struct CAMSV_PORTS_INFO), sizeof(struct video_device),
		sizeof(struct media_pad), sizeof(struct vb2_queue));
	dprintk(4, "sizeof v4l2_pix_format_mplane %td, v4l2_subdev %td, v4l2_mbus_framefmt %td, camsv_device %td\n",
		sizeof(struct v4l2_pix_format_mplane), sizeof(struct v4l2_subdev),
		sizeof(struct v4l2_mbus_framefmt), sizeof(struct camsv_device));

	dprintk(4, "sizeof camsv_buffer %td\n",
		sizeof(struct camsv_buffer));

	switch (cmd) {
	case ISP_CANMSV_INIT:
		return camsv_init(camsv, arg);

	case ISP_CANMSV_UNINIT:
		return camsv_uninit(camsv, arg);

	case ISP_CANMSV_WAIT_IRQ:
	{
		ret = camsv_VF_WAIT_IRQ(camsv_m, arg);
		if (ret == MFALSE) {
			dprintk(4, "wait Irq fail\n");
			return -EFAULT;
		}
		return 0;
	}
	default:
		return -ENOIOCTLCMD;
	}
}

#ifdef CONFIG_COMPAT
static long _camsv_ioctl(struct v4l2_subdev *sd, unsigned int cmd, unsigned long arg)
{
	dprintk(3, "64 %s %d, cmd %x\n", __func__, g_CamSVUserCt, cmd);
	return camsv_ioctl(sd, cmd, compat_ptr(arg));
}
#endif

/*******************************************************************************
 *
 ********************************************************************************/
static int camsv_open(
	struct file *pFile)
{
	int Ret = 0;
	unsigned int i, j;
	int q = 0, p = 0;
	struct ISP_USER_INFO_STRUCT *pUserInfo;
	struct camsv_fh *pCamsvfh;

	dprintk(3, "- E. UserCount: %d.\n", IspInfo.UserCount);

	/*  */
	spin_lock(&(IspInfo.SpinLockIspRef));

	pCamsvfh = kmalloc(sizeof(struct camsv_fh), GFP_ATOMIC);
	if (pCamsvfh == NULL) {
		LOG_INF("ERROR: kmalloc failed, (process, pid, tgid)=(%s, %d, %d)\n",
			current->comm, current->pid, current->tgid);
		Ret = -ENOMEM;
	} else {
		pUserInfo = (struct ISP_USER_INFO_STRUCT *)&(pCamsvfh->pUserInfo);
		pUserInfo->Pid = current->pid;
		pUserInfo->Tid = current->tgid;

		//get video device
		pCamsvfh->vdec = video_devdata(pFile);

		//init v4l2 handle
		v4l2_fh_init(&pCamsvfh->vfh, pCamsvfh->vdec);
		pFile->private_data = &pCamsvfh->vfh;
		v4l2_fh_add(&pCamsvfh->vfh);

		dprintk(3, "vfh %p, pCamsvfh->vdec->queue %p, entity.name %s\n",
			pFile->private_data, pCamsvfh->vdec->queue, pCamsvfh->vdec->entity.name);
	}
	/*  */
	if (IspInfo.UserCount > 0) {
		IspInfo.UserCount++;
		spin_unlock(&(IspInfo.SpinLockIspRef));
		dprintk(3, "Curr UserCount(%d), (process, pid, tgid)=(%s, %d, %d), users exist\n",
			IspInfo.UserCount, current->comm, current->pid, current->tgid);
		goto EXIT;
	} else {
		IspInfo.UserCount++;
		spin_unlock(&(IspInfo.SpinLockIspRef));

		dprintk(3, "Curr UserCount(%d), (process, pid, tgid)=(%s, %d, %d), first user\n",
			IspInfo.UserCount, current->comm, current->pid, current->tgid);
	}

	/* do wait queue head init when re-enter in camera */
	/*  */
	for (i = 0; i < IRQ_USER_NUM_MAX; i++) {
		FirstUnusedIrqUserKey = 1;
		strncpy((void *)IrqUserKey_UserInfo[i].userName, "DefaultUserNametoAllocMem", USERKEY_STR_LEN);
		IrqUserKey_UserInfo[i].userKey = -1;
	}

	IspInfo.BufInfo.Read.pData = kmalloc(ISP_BUF_SIZE, GFP_ATOMIC);
	IspInfo.BufInfo.Read.Size = ISP_BUF_SIZE;
	IspInfo.BufInfo.Read.Status = ISP_BUF_STATUS_EMPTY;
	if (IspInfo.BufInfo.Read.pData == NULL) {
		LOG_INF("ERROR: BufRead kmalloc failed\n");
		Ret = -ENOMEM;
		goto EXIT;
	}

	/*  */
	for (i = 0; i < ISP_IRQ_TYPE_AMOUNT; i++) {
		for (j = 0; j < ISP_IRQ_ST_AMOUNT; j++) {
			for (q = 0; q < IRQ_USER_NUM_MAX; q++) {
				IspInfo.IrqInfo.Status[i][j][q] = 0;
				IspInfo.IrqInfo.MarkedFlag[i][j][q] = 0;
				for (p = 0; p < 32; p++) {
					IspInfo.IrqInfo.MarkedTime_sec[i][p][q] = 0;
					IspInfo.IrqInfo.MarkedTime_usec[i][p][q] = 0;
					IspInfo.IrqInfo.PassedBySigCnt[i][p][q] = 0;
					IspInfo.IrqInfo.LastestSigTime_sec[i][p] = 0;
					IspInfo.IrqInfo.LastestSigTime_usec[i][p] = 0;
				}
			}
		}
	}
	/* reset backup regs*/
	memset(g_BkReg, 0, sizeof(struct _isp_bk_reg_t) * ISP_IRQ_TYPE_AMOUNT);

#ifdef ENABLE_KEEP_ION_HANDLE
	/* create ion client*/
	mutex_lock(&ion_client_mutex);
	ISP_ion_init();
	mutex_unlock(&ion_client_mutex);
#endif

#ifdef KERNEL_LOG
	IspInfo.DebugMask = (ISP_DBG_INT);
#endif
	/*  */
EXIT:
	if (Ret < 0) {
		if (IspInfo.BufInfo.Read.pData != NULL) {
			kfree(IspInfo.BufInfo.Read.pData);
			IspInfo.BufInfo.Read.pData = NULL;
		}
	} else {
		/* Enable clock */
		ISP_EnableClock(MTRUE);
#ifndef CAMSV_V4L2
		if (IspInfo.UserCount == 1)
			ISP_ConfigDMAControl();
#endif
		dprintk(3, "isp open G_u4EnableClockCount: %d\n", G_u4EnableClockCount);
	}

	dprintk(3, "- X. Ret: %d. UserCount: %d. G_u4EnableClockCount:%d\n", Ret,
		IspInfo.UserCount, G_u4EnableClockCount);

	return Ret;

}

#ifndef CAMSV_V4L2
/*******************************************************************************
 *
 ********************************************************************************/
static inline void camsv_StopHW(int module)
{
	unsigned int regTGSt, loopCnt;
	int ret = 0;
	struct ISP_WAIT_IRQ_STRUCT waitirq;
	ktime_t             time;
	unsigned long long  sec = 0, m_sec = 0;
	unsigned long long  timeoutMs = 500000000;/*500ms*/
	char moduleName[128];

	/* wait TG idle*/
	loopCnt = 3;
	switch (module) {
	case ISP_CAM_A_IDX:
		strncpy(moduleName, "CAMA", 5);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAM_A_ST;
		break;
	case ISP_CAM_B_IDX:
		strncpy(moduleName, "CAMB", 5);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAM_B_ST;
		break;
	default:
		strncpy(moduleName, "CAMC", 5);
		goto RESET;
	}
	waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_WAIT;
	waitirq.EventInfo.Status = VS_INT_ST;
	waitirq.EventInfo.St_type = SIGNAL_INT;
	waitirq.EventInfo.Timeout = 0x100;
	waitirq.EventInfo.UserKey = 0x0;
	waitirq.bDumpReg = 0;

	do {
		regTGSt = (ISP_RD32(CAM_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
		if (regTGSt == 1)
			break;

		dprintk(3, "%s: wait 1VD (%d)\n", moduleName, loopCnt);
		ret = ISP_WaitIrq(&waitirq);
		/* first wait is clear wait, others are non-clear wait */
		waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_NONE;
	} while (--loopCnt);

	if (-ERESTARTSYS == ret) {
		dprintk(3, "%s: interrupt by system signal, wait idle\n", moduleName);
		/* timer*/
		time = ktime_get();
		m_sec = time;

		while (regTGSt != 1) {
			regTGSt = (ISP_RD32(CAM_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
			/*timer*/
			time = ktime_get();
			sec = time;
			/* wait time>timeoutMs, break */
			if ((sec - m_sec) > timeoutMs)
				break;
		}
		if (regTGSt == 1)
			dprintk(3, "%s: wait idle done\n", moduleName);
		else
			dprintk(3, "%s: wait idle timeout(%lld)\n", moduleName, (sec - m_sec));
	}

RESET:
	dprintk(3, "%s: reset\n", moduleName);
	/* timer*/
	time = ktime_get();
	m_sec = time;

	/* Reset*/
	ISP_WR32(CAM_REG_CTL_SW_CTL(module), 0x0);
	ISP_WR32(CAM_REG_CTL_SW_CTL(module), 0x1);
	while (ISP_RD32(CAM_REG_CTL_SW_CTL(module)) != 0x2) {
		/*LOG_DBG("%s resetting...\n", moduleName);*/
		/*timer*/
		time = ktime_get();
		sec = time;
		/* wait time>timeoutMs, break */
		if ((sec  - m_sec) > timeoutMs) {
			LOG_INF("%s: wait SW idle timeout\n", moduleName);
			break;
		}
	}

	ISP_WR32(CAM_REG_CTL_SW_CTL(module), 0x4);
	ISP_WR32(CAM_REG_CTL_SW_CTL(module), 0x0);
	regTGSt = (ISP_RD32(CAM_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
	dprintk(3, "%s_TG_ST(%d)_SW_ST(0x%x)\n", moduleName, regTGSt,
		ISP_RD32(CAM_REG_CTL_SW_CTL(module)));

	ISP_WR32(CAM_UNI_REG_TOP_SW_CTL(ISP_UNI_A_IDX), 0x1001);

	time = ktime_get();
	m_sec = time;
	while ((ISP_RD32(CAM_UNI_REG_TOP_SW_CTL(ISP_UNI_A_IDX)) & 0x00000002) != 0x2) {
		time = ktime_get();
		sec = time;
		/* wait time>timeoutMs, break */
		if ((sec  - m_sec) > (timeoutMs/50000)) {
			LOG_INF("%s: wait SW RST ST 50000 timeout\n", moduleName);
			break;
		}
	}

	ISP_WR32(CAM_UNI_REG_TOP_SW_CTL(ISP_UNI_A_IDX), 0x4);
	ISP_WR32(CAM_UNI_REG_TOP_SW_CTL(ISP_UNI_A_IDX), 0x0);
	/*disable CMOS*/
	ISP_WR32(CAM_REG_TG_SEN_MODE(module),
		(ISP_RD32(CAM_REG_TG_SEN_MODE(module))&0xfffffffe));

}
#endif

/*******************************************************************************
 *
 ********************************************************************************/
static inline void camsv_StopSVHW(int module)
{
	unsigned int regTGSt, loopCnt;
	int ret = 0;
	struct ISP_WAIT_IRQ_STRUCT waitirq;
	ktime_t             time;
	unsigned long long  sec = 0, m_sec = 0;
	unsigned long long  timeoutMs = 500000000;/*500ms*/
	char moduleName[128];

	/* wait TG idle*/
	loopCnt = 3;
	switch (module) {
	case ISP_CAMSV0_IDX:
		strncpy(moduleName, "CAMSV0", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_0_ST;
		break;
	case ISP_CAMSV1_IDX:
		strncpy(moduleName, "CAMSV1", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_1_ST;
		break;
	case ISP_CAMSV2_IDX:
		strncpy(moduleName, "CAMSV2", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_2_ST;
		break;
	case ISP_CAMSV3_IDX:
		strncpy(moduleName, "CAMSV3", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_3_ST;
		break;
	case ISP_CAMSV4_IDX:
		strncpy(moduleName, "CAMSV4", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_4_ST;
		break;
	default:
		strncpy(moduleName, "CAMSV5", 7);
		waitirq.Type = ISP_IRQ_TYPE_INT_CAMSV_5_ST;
		break;
	}
	waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_WAIT;
	waitirq.EventInfo.Status = VS_INT_ST;
	waitirq.EventInfo.St_type = SIGNAL_INT;
	waitirq.EventInfo.Timeout = 0x100;
	waitirq.EventInfo.UserKey = 0x0;
	waitirq.bDumpReg = 0;

	do {
		regTGSt = (ISP_RD32(CAMSV_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
		if (regTGSt == 1)
			break;

		dprintk(3, "%s: wait 1VD (%d)\n", moduleName, loopCnt);
		ret = ISP_WaitIrq(&waitirq);
		/* first wait is clear wait, others are non-clear wait */
		waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_NONE;
	} while (--loopCnt);

	if (-ERESTARTSYS == ret) {
		dprintk(3, "%s: interrupt by system signal, wait idle\n", moduleName);
		/* timer*/
		time = ktime_get();
		m_sec = time;

		while (regTGSt != 1) {
			regTGSt = (ISP_RD32(CAMSV_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
			/*timer*/
			time = ktime_get();
			sec = time;
			/* wait time>timeoutMs, break */
			if ((sec - m_sec) > timeoutMs)
				break;
		}
		if (regTGSt == 1)
			LOG_INF("%s: wait idle done\n", moduleName);
		else
			LOG_INF("%s: wait idle timeout(%lld)\n", moduleName, (sec - m_sec));
	}

	dprintk(3, "%s: reset\n", moduleName);
	/* timer*/
	time = ktime_get();
	m_sec = time;

	/* Reset*/
	ISP_WR32(CAMSV_REG_SW_CTL(module), 0x4);
	ISP_WR32(CAMSV_REG_SW_CTL(module), 0x0);
	ISP_WR32(CAMSV_REG_SW_CTL(module), 0x1);
	while (ISP_RD32(CAMSV_REG_SW_CTL(module)) != 0x3) {
		/*LOG_DBG("%s resetting...\n", moduleName);*/
		/*timer*/
		time = ktime_get();
		sec = time;
		/* wait time>timeoutMs, break */
		if ((sec  - m_sec) > timeoutMs) {
			dprintk(3, "%s: wait SW idle timeout\n", moduleName);
			break;
		}
	}
	ISP_WR32(CAMSV_REG_SW_CTL(module), 0x0);
	regTGSt = (ISP_RD32(CAMSV_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
	dprintk(3, "%s_TG_ST(%d)_SW_ST(0x%x)\n", moduleName, regTGSt,
		ISP_RD32(CAMSV_REG_SW_CTL(module)));

	/*disable CMOS*/
	ISP_WR32(CAMSV_REG_TG_SEN_MODE(module),
		(ISP_RD32(CAMSV_REG_TG_SEN_MODE(module))&0xfffffffe));

}

/*******************************************************************************
 *
 ********************************************************************************/
static int camsv_release(
	struct file *pFile)
{
	struct video_device *vdec;
	struct v4l2_fh *vfh = pFile->private_data;
	struct camsv_fh *pCamsvfh = container_of(vfh, struct camsv_fh, vfh);
	unsigned int Reg;
	unsigned int i = 0;

	vdec = pCamsvfh->vdec;
	dprintk(3, "- E. UserCount: %d. %p, vdec %p\n", IspInfo.UserCount, pCamsvfh, vdec);

	/*  */
	/* LOG_DBG("UserCount(%d)",IspInfo.UserCount); */
	/*  */

	if (pFile->private_data != NULL) {
		/* Release the file handle. */
		vb2_fop_release(pFile);
		pFile->private_data = NULL;
	}

	/*      */
	spin_lock(&(IspInfo.SpinLockIspRef));
	IspInfo.UserCount--;
	if (IspInfo.UserCount > 0) {
		spin_unlock(&(IspInfo.SpinLockIspRef));
		dprintk(3, "Curr UserCount(%d), (process, pid, tgid)=(%s, %d, %d),	users exist",
			IspInfo.UserCount, current->comm, current->pid, current->tgid);
		goto EXIT;
	} else {
		spin_unlock(&(IspInfo.SpinLockIspRef));
	}

	/*      */
	dprintk(3, "Curr UserCount(%d), (process, pid, tgid)=(%s, %d, %d), log_limit_line(%d),	last user",
		IspInfo.UserCount, current->comm, current->pid, current->tgid, pr_detect_count);

#ifndef CAMSV_V4L2
	for (i = ISP_CAM_A_IDX; i < ISP_CAMSV0_IDX; i++) {
		/* Close VF when ISP_release */
		/* reason of close vf is to make sure camera can serve regular after previous abnormal exit */
		Reg = ISP_RD32(CAM_REG_TG_VF_CON(i));
		Reg &= 0xfffffffE;/* close Vfinder */
		ISP_WR32(CAM_REG_TG_VF_CON(i), Reg);

/* Set DMX_SEL = 0 when ISP_release */
/* Reson: If twin is enabled, the twin module's DMX_SEL will be set to 1.
 *	  It will encounter err when run single path and other module dmx_sel = 1
 **/
		Reg = ISP_RD32(CAM_REG_CTL_SEL(i));
		Reg &= 0xfffffff8;/* set dmx to 0 */
		ISP_WR32(CAM_REG_CTL_SEL(i), Reg);

/* Reset Twin status.
 *  If previous camera run in twin mode,
 *  then mediaserver died, no one clear this status.
 *  Next camera runs in single mode, and it will not update CQ0
 */
		ISP_WR32(CAM_REG_CTL_TWIN_STATUS(i), 0x0);
	}
#endif
	for (i = ISP_CAMSV0_IDX; i <= ISP_CAMSV5_IDX; i++) {
		Reg = ISP_RD32(CAMSV_REG_TG_VF_CON(i));
		Reg &= 0xfffffffE;/* close Vfinder */
		ISP_WR32(CAMSV_REG_TG_VF_CON(i), Reg);
	}

	/* why i add this wake_unlock here, because     the     Ap is not expected to be dead. */
	/* The driver must releae the wakelock, otherwise the system will not enter     */
	/* the power-saving mode */
	if (g_WaitLockCt) {
		dprintk(3, "wakelock disable!! cnt(%d)\n", g_WaitLockCt);
#ifdef CONFIG_PM_WAKELOCKS
		__pm_relax(&isp_wake_lock);
#else
		wake_unlock(&isp_wake_lock);
#endif
		g_WaitLockCt = 0;
	}
	/* reset */
	/*      */
	for (i = 0; i < IRQ_USER_NUM_MAX; i++) {
		FirstUnusedIrqUserKey = 1;
		strncpy((void *)IrqUserKey_UserInfo[i].userName, "DefaultUserNametoAllocMem", USERKEY_STR_LEN);
		IrqUserKey_UserInfo[i].userKey = -1;
	}
	if (IspInfo.BufInfo.Read.pData != NULL) {
		kfree(IspInfo.BufInfo.Read.pData);
		IspInfo.BufInfo.Read.pData = NULL;
		IspInfo.BufInfo.Read.Size = 0;
		IspInfo.BufInfo.Read.Status = ISP_BUF_STATUS_EMPTY;
	}

	/* reset backup regs*/
	memset(g_BkReg, 0, sizeof(struct _isp_bk_reg_t) * ISP_IRQ_TYPE_AMOUNT);
	/*  */
#ifdef ENABLE_KEEP_ION_HANDLE
	for (i = ISP_CAMSV0_IDX; i < ISP_CAMSV4_IDX; i++)
		camsv_StopSVHW(i);

#ifndef CAMSV_V4L2
	camsv_StopHW(ISP_CAM_A_IDX);
	camsv_StopHW(ISP_CAM_B_IDX);
	camsv_StopHW(ISP_CAM_C_IDX);
#endif

	/* free keep ion handles, then destroy ion client*/
	for (i = 0; i < ISP_DEV_NODE_NUM; i++) {
		if (gION_TBL[i].node != ISP_DEV_NODE_NUM)
			ISP_ion_free_handle_by_module(i);
	}

	mutex_lock(&ion_client_mutex);
	ISP_ion_uninit();
	mutex_unlock(&ion_client_mutex);
#endif

/* Disable clock.
 *  1. clkmgr: G_u4EnableClockCount=0, call clk_enable/disable
 *  2. CCF: call clk_enable/disable every time
 *     -> when IspInfo.UserCount, disable all ISP clk
 */
	spin_lock(&(IspInfo.SpinLockClock));
	i = G_u4EnableClockCount;
	spin_unlock(&(IspInfo.SpinLockClock));
	while (i > 0) {
		ISP_EnableClock(MFALSE);
		i--;
	}

EXIT:

	dprintk(3, "- X. UserCount: %d. G_u4EnableClockCount:%d", IspInfo.UserCount,
		G_u4EnableClockCount);
	return 0;
}


/*******************************************************************************
 *
 ********************************************************************************/
static int camsv_mmap(struct file *pFile, struct vm_area_struct *pVma)
{
	unsigned long length = 0;
	unsigned int pfn = 0x0;

	/*LOG_DBG("- E.");*/
	length = (pVma->vm_end - pVma->vm_start);
	/*  */
	pVma->vm_page_prot = pgprot_noncached(pVma->vm_page_prot);
	pfn = pVma->vm_pgoff << PAGE_SHIFT;

	dprintk(3, "ISP_mmap: vm_pgoff(0x%lx),pfn(0x%x),phy(0x%lx),vm_start(0x%lx),vm_end(0x%lx),length(0x%lx)\n",
		pVma->vm_pgoff, pfn, pVma->vm_pgoff << PAGE_SHIFT, pVma->vm_start, pVma->vm_end, length);

	switch (pfn) {
	case CAM_A_BASE_HW:
	case CAM_B_BASE_HW:
	case CAM_C_BASE_HW:
		if (length > ISP_REG_RANGE) {
			LOG_NOTICE("mmap range error :module(0x%x) length(0x%lx),ISP_REG_RANGE(0x%lx)!\n",
				pfn, length, ISP_REG_RANGE);
			return -EAGAIN;
		}
		break;
	case CAMSV_0_BASE_HW:
	case CAMSV_1_BASE_HW:
	case CAMSV_2_BASE_HW:
	case CAMSV_3_BASE_HW:
	case CAMSV_4_BASE_HW:
	case CAMSV_5_BASE_HW:
	case UNI_A_BASE_HW:
		if (length > ISP_REG_RANGE/2) {
			LOG_NOTICE("mmap range error :module(0x%x) length(0x%lx),ISP_REG_RANGE(0x%lx)!\n",
				pfn, length, ISP_REG_RANGE/2);
			return -EAGAIN;
		}
		break;
	default:
		LOG_NOTICE("Illegal starting HW addr for mmap!\n");
		return -EAGAIN;
	}
	if (remap_pfn_range(pVma, pVma->vm_start, pVma->vm_pgoff, pVma->vm_end - pVma->vm_start, pVma->vm_page_prot))
		return -EAGAIN;

	/*  */
	return 0;
}



static const struct v4l2_subdev_core_ops camsv_subdev_core_ops = {
	.ioctl = camsv_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = _camsv_ioctl,
#endif
	.subscribe_event = camsv_subdev_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops camsv_subdev_video_ops = {};

static const struct v4l2_subdev_pad_ops camsv_subdev_pad_ops = {
	.link_validate = v4l2_subdev_link_validate_default,
	.get_fmt = camsv_subdev_get_fmt,
	.set_fmt = camsv_subdev_set_fmt,
	.enum_mbus_code = camsv_subdev_enum_mbus_code,
};


static const struct v4l2_subdev_ops camsv_subdev_ops = {
	.core = &camsv_subdev_core_ops,
	.video = &camsv_subdev_video_ops,
	.pad = &camsv_subdev_pad_ops,
};


static const struct v4l2_file_operations camsv_v4l2_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = video_ioctl2,
	.poll = vb2_fop_poll,
	.open = camsv_open,
	.release = camsv_release,
	.mmap = camsv_mmap,
};

static const struct v4l2_ioctl_ops camsv_v4l2_ioctl_ops = {
	.vidioc_querycap = camsv_v4l2_querycap,
	.vidioc_enum_fmt_vid_cap_mplane = camsv_v4l2_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = camsv_v4l2_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = camsv_v4l2_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = camsv_v4l2_try_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,

	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,

	.vidioc_default = camsv_v4l2_vidioc_default,
};

static const struct vb2_ops camsv_vb2_ops = {
	.buf_init = camsv_vb2_buf_init,
	.buf_queue = camsv_vb2_buf_queue,
	.buf_cleanup = camsv_vb2_buf_cleanup,
	.queue_setup = camsv_vb2_queue_setup,
	.start_streaming = camsv_vb2_start_streaming,
	.stop_streaming = camsv_vb2_stop_streaming,

	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
};

static const struct vb2_mem_ops camsv_vb2_mem_op = {
	.get_userptr		= camsv_vb2_get_userptr,
	.put_userptr		= camsv_vb2_put_userptr,
};

/******* V4L2 sub-device asynchronous registration callbacks***********/

struct sensor_async_subdev {
	struct v4l2_async_subdev asd;
	struct camsv_bus_info businfo;
};


/* The .bound() notifier callback when a match is found */
static int camsv_notifier_bound(struct v4l2_async_notifier *notifier,
			       struct v4l2_subdev *sd,
			       struct v4l2_async_subdev *asd)
{
	struct camsv_device *camsv = container_of(notifier,
					struct camsv_device, notifier);
	struct sensor_async_subdev *s_asd = container_of(asd,
					struct sensor_async_subdev, asd);
	struct camsv_Module *camsv_m;

	if (camsv->camsv_module[s_asd->businfo.port].sensor)
		return -EBUSY;

	camsv_m = &camsv->camsv_module[s_asd->businfo.port];

	camsv_m->businfo = s_asd->businfo;
	camsv_m->sensor = sd;
	camsv_m->base = camsv->base;

	return 0;
}

/* The .unbind callback */
static void camsv_notifier_unbind(struct v4l2_async_notifier *notifier,
				 struct v4l2_subdev *sd,
				 struct v4l2_async_subdev *asd)
{
	struct camsv_device *camsv = container_of(notifier,
						struct camsv_device, notifier);
	struct sensor_async_subdev *s_asd = container_of(asd,
					struct sensor_async_subdev, asd);

	camsv->camsv_module[s_asd->businfo.port].sensor = NULL;
}

/* .complete() is called after all subdevices have been located */
static int camsv_notifier_complete(struct v4l2_async_notifier *notifier)
{
	struct camsv_device *camsv = container_of(notifier, struct camsv_device,
						notifier);
	struct sensor_async_subdev *s_asd;
	struct camsv_Module *camsv_m;
	unsigned int i, pad;
	int ret;

	for (i = 0; i < notifier->num_subdevs; i++) {
		s_asd = container_of(camsv->notifier.subdevs[i],
				     struct sensor_async_subdev,
				     asd);
		camsv_m = &camsv->camsv_module[s_asd->businfo.port];

		for (pad = 0; pad < camsv_m->sensor->entity.num_pads; pad++)
			if (camsv_m->sensor->entity.pads[pad].flags &
					MEDIA_PAD_FL_SOURCE)
				break;

		if (pad == camsv_m->sensor->entity.num_pads) {
			dev_err(camsv->dev,
				"failed to find src pad for %s\n",
				camsv_m->sensor->name);

			return -ENXIO;
		}

		ret = media_create_pad_link(
				&camsv_m->sensor->entity, pad,
				&camsv_m->subdev.entity, CAMSV_PAD_SINK,
				MEDIA_LNK_FL_ENABLED);
		if (ret) {
			dev_err(camsv->dev,
				"failed to create link for %s\n",
				camsv->camsv_module[i].sensor->name);

			return ret;
		}
	}

	return v4l2_device_register_subdev_nodes(&camsv->v4l2_dev);
}

static int camsv_notifier_init(struct camsv_device *camsv)
{
	int ret;

	camsv->notifier.bound = camsv_notifier_bound;
	camsv->notifier.unbind = camsv_notifier_unbind;
	camsv->notifier.complete = camsv_notifier_complete;

	ret = v4l2_async_notifier_register(&camsv->v4l2_dev, &camsv->notifier);
	if (ret) {
		dev_err(camsv->dev,
			"failed to register async notifier : %d\n", ret);
		ret = 0;
	}

	return ret;
}

static int camsv_link_validate(struct media_link *link)
{
	return v4l2_subdev_link_validate(link);
}

/**************** Queue initialization ****************/
static const struct media_entity_operations camsv_media_ops = {
	.link_validate = camsv_link_validate,
};

static void v4l2_device_release_camsv_subdev_node(struct video_device *vdev)
{
	struct v4l2_subdev *sd = video_get_drvdata(vdev);

	dev_dbg(sd->dev, "%s\n", __func__);
	sd->devnode = NULL;
	kzfree(vdev);
}

static int camsv_module_init(struct camsv_device *camsv, struct camsv_Module *camsv_m)
{
	static const u32 default_width = 1920;
	static const u32 default_height = 1080;
	const struct camsv_fmt dflt_fmt = camsv_formats[0];
	struct video_device *vdev = &camsv_m->vdev;/* get 1st instance*/
	struct video_device *cam_vdev;
	struct vb2_queue *vbq = &camsv_m->vbq;/* get 1st instance*/
	struct v4l2_subdev *subdev = &camsv_m->subdev;
	struct v4l2_mbus_framefmt *fmt;
	struct media_pad *vdev_pad = &camsv_m->vdev_pad;/* get 1st instance*/
	struct v4l2_pix_format_mplane *format = &camsv_m->format;/* get 1st instance*/
	struct CAMSV_PORT_INFO *in_ptr =  &camsv_m->camsv_port_input;
	struct CAMSV_PORT_INFO *out_ptr =  &camsv_m->camsv_port_output;
	struct list_head *capture =  &camsv_m->capture;
	struct v4l2_ctrl_handler *hdl;
	int r, i;

	/* Initialize miscellaneous variables */
	mutex_init(&camsv_m->lock);

	/* Initialize formats to default values */
	fmt = &camsv_m->subdev_fmt;
	fmt->width = default_width;
	fmt->height = default_height;
	fmt->code = dflt_fmt.mbus_code;
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	fmt->quantization = V4L2_QUANTIZATION_DEFAULT;
	fmt->xfer_func = V4L2_XFER_FUNC_DEFAULT;

	/* Initialize media entities */
	r = media_entity_pads_init(&subdev->entity, CAMSV_PADS, camsv_m->subdev_pads);
	if (r) {
		dev_err(camsv->dev,
			"failed initialize subdev media entity (%d)\n", r);
		goto fail_subdev_media_entity;
	}

	for (i = 0; i < (CAMSV_PADS/2); i++) {
		camsv_m->subdev_pads[i].flags = (MEDIA_PAD_FL_SINK | MEDIA_PAD_FL_MUST_CONNECT);
		camsv_m->subdev_pads[i+ISP_CAMSV0_SOURCE].flags = MEDIA_PAD_FL_SOURCE;
	}
	subdev->entity.ops = &camsv_media_ops;

	/* Initialize subdev */
	v4l2_subdev_init(subdev, &camsv_subdev_ops);
	subdev->flags = V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	subdev->owner = THIS_MODULE;
	snprintf(subdev->name, sizeof(subdev->name),
		 CAMSV_ENTITY_NAME " %td", camsv_m - camsv->camsv_module);
	v4l2_set_subdevdata(subdev, camsv);
	r = v4l2_device_register_subdev(&camsv->v4l2_dev, subdev);
	if (r) {
		dev_err(camsv->dev,
			"failed initialize subdev (%d)\n", r);
		goto fail_vdev_media_entity;
	}

	/* register subdevice */
	if (!(subdev->flags & V4L2_SUBDEV_FL_HAS_DEVNODE)) {
		r = EINVAL;
		goto fail_vdev_media_entity;
	}

	cam_vdev = kzalloc(sizeof(*cam_vdev), GFP_KERNEL);
	if (!cam_vdev) {
		r = -ENOMEM;
		goto fail_vdev_media_entity;
	}

	video_set_drvdata(cam_vdev, subdev);
	strlcpy(cam_vdev->name, subdev->name, sizeof(cam_vdev->name));
	cam_vdev->v4l2_dev = &camsv->v4l2_dev;
	cam_vdev->fops = &v4l2_subdev_fops;
	cam_vdev->release = v4l2_device_release_camsv_subdev_node;
	cam_vdev->ctrl_handler = subdev->ctrl_handler;
	r = __video_register_device(cam_vdev, VFL_TYPE_SUBDEV, -1, 1,
					  subdev->owner);
	if (r < 0)
		goto fail_reg_subdev;

#if defined(CONFIG_MEDIA_CONTROLLER)
	subdev->entity.info.dev.major = VIDEO_MAJOR;
	subdev->entity.info.dev.minor = cam_vdev->minor;
	subdev->entity.name = video_device_node_name(cam_vdev);
#endif
	subdev->devnode = cam_vdev;

	/* init video devices(CamSV output) */
	vdev = &camsv_m->vdev;
	vdev_pad = &camsv_m->vdev_pad;
	r = media_entity_pads_init(&vdev->entity, CAMSV_PADS, vdev_pad);
	if (r) {
		dev_err(camsv->dev,
			"failed initialize %d-th videodev media entity (%d)\n", i, r);
		goto fail_reg_subdev;
	}

	vdev_pad = &camsv_m->vdev_pad;
	vdev = &camsv_m->vdev;

	vdev_pad->flags = (MEDIA_PAD_FL_SINK | MEDIA_PAD_FL_MUST_CONNECT);
	vdev->entity.ops = &camsv_media_ops;

	{
		vdev = &camsv_m->vdev;
		vbq = &camsv_m->vbq;
		format = &camsv_m->format;
		in_ptr = &camsv_m->camsv_port_input;
		out_ptr = &camsv_m->camsv_port_output;
		capture = &camsv_m->capture;
		hdl = &camsv_m->hdl;

		INIT_LIST_HEAD(capture);

		format->width = default_width;
		format->height = default_height;
		format->pixelformat = dflt_fmt.fourcc;
		format->colorspace = V4L2_COLORSPACE_RAW;
		format->field = V4L2_FIELD_NONE;
		format->num_planes = 1;
		format->plane_fmt[0].bytesperline =
					camsv_bytesperline(format->width);
		format->plane_fmt[0].sizeimage = format->plane_fmt[0].bytesperline *
							format->height;

		/* Initialize vbq */
		vbq->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		vbq->io_modes = VB2_USERPTR | VB2_MMAP | VB2_DMABUF;
		vbq->ops = &camsv_vb2_ops;
		vbq->mem_ops = &camsv_vb2_mem_op;
		vbq->buf_struct_size = sizeof(struct camsv_buffer);
		vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
		vbq->min_buffers_needed = 1;
		vbq->drv_priv = camsv;
		vbq->lock = &camsv_m->lock;
		vbq->owner = NULL;
		r = vb2_queue_init(vbq);
		if (r) {
			dev_err(camsv->dev,
				"failed to initialize videobuf2 queue (%d)\n", r);
			goto fail_vbq;
		}

		/* Initialize vdev */
		snprintf(vdev->name, sizeof(vdev->name),
			 "%s %td", CAMSV_NAME, camsv_m - camsv->camsv_module);
		vdev->release = video_device_release_empty;
		vdev->fops = &camsv_v4l2_fops;
		vdev->ioctl_ops = &camsv_v4l2_ioctl_ops;
		vdev->lock = &camsv->lock;
		vdev->v4l2_dev = &camsv->v4l2_dev;
		vdev->queue = &camsv_m->vbq;
		vdev->ctrl_handler = hdl;
		video_set_drvdata(vdev, camsv);

		dprintk(3, "name %s\n", vdev->name);

		r = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
		if (r) {
			dev_err(camsv->dev,
				"failed to register video device (%d)\n", r);
			goto fail_vdev;
		}
#if defined(CONFIG_MEDIA_CONTROLLER)
		vdev->entity.info.dev.major = VIDEO_MAJOR;
		vdev->entity.info.dev.minor = vdev->minor;
		vdev->entity.name = video_device_node_name(vdev);
#endif

		r = media_create_pad_link(
			&subdev->entity, CAMSV_PAD_SOURCE, &vdev->entity, 0,
			MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE);
		if (r)
			goto fail_link;
	}

	return 0;

fail_link:
	video_unregister_device(&camsv_m->vdev);
fail_vdev:
	vb2_queue_release(vbq);
fail_vbq:
	v4l2_device_unregister_subdev(subdev);
	media_entity_cleanup(&vdev->entity);
fail_reg_subdev:
	kfree(cam_vdev);
fail_vdev_media_entity:
	media_entity_cleanup(&subdev->entity);
fail_subdev_media_entity:
	mutex_destroy(&camsv_m->lock);

	return r;
}

static void camsv_module_exit(struct camsv_device *camsv, struct camsv_Module *camsv_m)
{
	struct camsv_device *camsvTmp = camsv;

	dprintk(3, "%s (%p) +\n", __func__, camsvTmp);

	video_unregister_device(&camsv_m->vdev);
	media_entity_cleanup(&camsv_m->vdev.entity);
	vb2_queue_release(&camsv_m->vbq);
	v4l2_device_unregister_subdev(&camsv_m->subdev);
	media_entity_cleanup(&camsv_m->subdev.entity);
	mutex_destroy(&camsv_m->lock);
	dprintk(3, "%s (%p) -\n", __func__, camsvTmp);
}

static int camsv_queues_init(struct camsv_device *camsv)
{
	int i, r;

	for (i = 0; i < CAMSV_MAX_MODULES; i++) {
		r = camsv_module_init(camsv, &camsv->camsv_module[i]);
		if (r)
			break;
	}

	if (i == CAMSV_MAX_MODULES)
		return 0;

	for (i--; i >= 0; i--)
		camsv_module_exit(camsv, &camsv->camsv_module[i]);

	return r;
}

/*******************************************************************************
 *
 ********************************************************************************/
static int ISP_camsv_probe(struct platform_device *pDev)
{
	int Ret = 0;
	/*    struct resource *pRes = NULL;*/
	int i = 0, j = 0;
	unsigned char n;
	unsigned int irq_info[3]; /* Record interrupts info from device tree */
	struct isp_device *_ispdev = NULL;
	struct device_node *node;
	struct platform_device *pDevTmp = pDev;
	struct device *dev;
	static struct camsv_device *camsv_d;
	int r;

#ifdef CONFIG_OF
	struct isp_device *isp_dev;
#endif

	dprintk(3, "- E. ISP driver probe. nr_isp_devs %d\n", nr_isp_devs);

	/* Get platform_device parameters */
#ifdef CONFIG_OF
	if (pDev == NULL) {
		dev_err(&pDev->dev, "pDev is NULL");
		return -ENXIO;
	}

	nr_isp_devs += 1;
	atomic_inc(&G_u4DevNodeCt);

	_ispdev = krealloc(isp_devs, sizeof(struct isp_device) * nr_isp_devs, GFP_KERNEL);
	if (!_ispdev) {
		dev_err(&pDev->dev, "Unable to allocate isp_devs\n");
		return -ENOMEM;
	}
	isp_devs = _ispdev;


	isp_dev = &(isp_devs[nr_isp_devs - 1]);
	isp_dev->dev = &pDev->dev;

	/* iomap registers */
	isp_dev->regs = of_iomap(pDev->dev.of_node, 0);
	if (!isp_dev->regs) {
		dev_err(&pDev->dev, "Unable to ioremap registers, of_iomap fail, nr_isp_devs=%d, devnode(%s).\n",
			nr_isp_devs, pDev->dev.of_node->name);
		return -ENOMEM;
	}

	dprintk(3, "nr_isp_devs=%d, devnode(%s), map_addr=0x%lx\n",
		nr_isp_devs, pDev->dev.of_node->name, (unsigned long)isp_dev->regs);

	/* Only register V4L2 driver in the 1st time */
	if (nr_isp_devs == 1) {
		//v4l2 --------------------------------------------------------------------
		dprintk(3, "- v4l2 probe start\n");
		camsv_d = devm_kzalloc(&pDev->dev, sizeof(*camsv_d), GFP_KERNEL);
		if (!camsv_d)
			return -ENOMEM;
		camsv_d->dev = &pDev->dev;

		camsv_d->base = of_iomap(pDev->dev.of_node, 0);

		dev_set_drvdata(&pDev->dev, camsv_d);

		mutex_init(&camsv_d->lock);
		dprintk(3, "- v4l2 probe 0, camsv_device->base %p\n", camsv_d->base);

		camsv_d->media_dev.dev = camsv_d->dev;
		strlcpy(camsv_d->media_dev.model, CAMSV_DEVICE_NAME,
			sizeof(camsv_d->media_dev.model));
		snprintf(camsv_d->media_dev.bus_info, sizeof(camsv_d->media_dev.bus_info),
			 "CAMSV:%s", dev_name(camsv_d->dev));

		camsv_d->media_dev.topology_version = 1;
		camsv_d->media_dev.hw_revision = 0;

		r = media_device_register(&camsv_d->media_dev);
		if (r < 0) {
			LOG_INF("fail at vb2_dma_sg_init_ctx\n");
			return -ENOMEM;
		}

		camsv_d->v4l2_dev.mdev = &camsv_d->media_dev;
		r = v4l2_device_register(&pDev->dev, &camsv_d->v4l2_dev);
		if (r) {
			dev_err(&pDev->dev,
				"failed to register V4L2 device (%d)\n", r);
			return -ENOMEM;
		}

		r = camsv_queues_init(camsv_d);
		if (r) {
			LOG_INF("fail at vb2_dma_sg_init_ctx\n");
			return -ENOMEM;
		}

		/* Register notifier for subdevices we care */
		r = camsv_notifier_init(camsv_d);
		if (r) {
			LOG_INF("fail at vb2_dma_sg_init_ctx\n");
			return -ENOMEM;
		}
		//v4l2 --------------------------------------------
	}

	/* get IRQ ID and request IRQ */
	isp_dev->irq = irq_of_parse_and_map(pDev->dev.of_node, 0);

	if (isp_dev->irq > 0) {
		/* Get IRQ Flag from device node */
		if (of_property_read_u32_array(pDev->dev.of_node, "interrupts", irq_info, ARRAY_SIZE(irq_info))) {
			dev_err(&pDev->dev, "get irq flags from DTS fail!!\n");
			return -ENODEV;
		}

		for (i = 0; i < ISP_IRQ_TYPE_AMOUNT; i++) {
			if ((strcmp(pDev->dev.of_node->name, IRQ_CAMSV_CB_TBL[i].device_name) == 0) &&
				(IRQ_CAMSV_CB_TBL[i].isr_fp != NULL)) {

				Ret = request_irq(isp_dev->irq, (irq_handler_t)IRQ_CAMSV_CB_TBL[i].isr_fp,
						  irq_info[2], (const char *)IRQ_CAMSV_CB_TBL[i].device_name, camsv_d);
				if (Ret) {
					dev_err(&pDev->dev,
					"request_irq fail, nr_isp_devs=%d, devnode(%s), irq=%d, ISR: %s\n",
					nr_isp_devs, pDev->dev.of_node->name,
					isp_dev->irq, IRQ_CAMSV_CB_TBL[i].device_name);
					return Ret;
				}

				dprintk(3, "nr_isp_devs=%d, devnode(%s), irq=%d, ISR: %s\n",
					nr_isp_devs, pDev->dev.of_node->name, isp_dev->irq,
					IRQ_CAMSV_CB_TBL[i].device_name);
				break;
			}
		}

		if (i >= ISP_IRQ_TYPE_AMOUNT)
			LOG_INF("No corresponding ISR!!: nr_isp_devs=%d, devnode(%s), irq=%d\n",
				nr_isp_devs, pDev->dev.of_node->name, isp_dev->irq);


	} else {
		LOG_INF("No IRQ!!: nr_isp_devs=%d, devnode(%s), irq=%d\n",
			nr_isp_devs, pDev->dev.of_node->name, isp_dev->irq);
	}

	/* Only register char driver in the 1st time */
	if (nr_isp_devs == 1) {
#endif

		/* Init spinlocks */
		spin_lock_init(&(IspInfo.SpinLockIspRef));
		spin_lock_init(&(IspInfo.SpinLockIsp));
		for (n = 0; n < ISP_IRQ_TYPE_AMOUNT; n++) {
			spin_lock_init(&(IspInfo.SpinLockIrq[n]));
			spin_lock_init(&(IspInfo.SpinLockIrqCnt[n]));
		}
		spin_lock_init(&(IspInfo.SpinLockRTBC));
		spin_lock_init(&(IspInfo.SpinLockClock));

		spin_lock_init(&(SpinLock_UserKey));
		#ifdef ENABLE_KEEP_ION_HANDLE
		for (i = 0; i < ISP_DEV_NODE_NUM; i++) {
			if (gION_TBL[i].node != ISP_DEV_NODE_NUM) {
				for (n = 0; n < _dma_max_wr_; n++)
					spin_lock_init(&(gION_TBL[i].pLock[n]));
			}
		}
		#endif

#ifndef EP_NO_CLKMGR /* CCF */

		dev = &pDevTmp->dev;

		node = of_parse_phandle(dev->of_node, "mediatek,larb", 0);
		if (!node) {
			LOG_ERR("no mediatek,larb found");
			return -ENXIO;
		}
		pDevTmp = of_find_device_by_node(node);
		if (!pDevTmp) {
			LOG_ERR("no mediatek,larb device found");
			return -ENXIO;
		}
		isp_clk.larbipu = &pDevTmp->dev;

		node = of_parse_phandle(dev->of_node, "mediatek,larb", 1);
		if (!node) {
			LOG_ERR("no mediatek,larb found");
			return -ENXIO;
		}

		pDevTmp = of_find_device_by_node(node);
		if (!pDevTmp) {
			LOG_ERR("no mediatek,larb device found");
			return -ENXIO;
		}

		isp_clk.larbcam = &pDevTmp->dev;
		isp_clk.dev = &pDev->dev;
		pDevTmp = pDev;

		if (!isp_clk.ISP_CAM_CAMSYS)
			isp_clk.ISP_CAM_CAMSYS = devm_clk_get(&pDev->dev, "CAMSYS_CAM_CGPDN");
		if (!isp_clk.ISP_CAM_CAMTG)
			isp_clk.ISP_CAM_CAMTG = devm_clk_get(&pDev->dev, "CAMSYS_CAMTG_CGPDN");
		if (!isp_clk.ISP_CAM_CAMSV0)
			isp_clk.ISP_CAM_CAMSV0 = devm_clk_get(&pDev->dev, "CAMSYS_CAMSV0_CGPDN");
		if (!isp_clk.ISP_CAM_CAMSV1)
			isp_clk.ISP_CAM_CAMSV1 = devm_clk_get(&pDev->dev, "CAMSYS_CAMSV1_CGPDN");
		if (!isp_clk.ISP_CAM_CAMSV2)
			isp_clk.ISP_CAM_CAMSV2 = devm_clk_get(&pDev->dev, "CAMSYS_CAMSV2_CGPDN");

		if (IS_ERR(isp_clk.ISP_CAM_CAMSYS)) {
			LOG_NOTICE("cannot get ISP_CAM_CAMSYS clock\n");
			return PTR_ERR(isp_clk.ISP_CAM_CAMSYS);
		}
		if (IS_ERR(isp_clk.ISP_CAM_CAMTG)) {
			LOG_NOTICE("cannot get ISP_CAM_CAMTG clock\n");
			return PTR_ERR(isp_clk.ISP_CAM_CAMTG);
		}
		if (IS_ERR(isp_clk.ISP_CAM_CAMSV0)) {
			LOG_NOTICE("cannot get ISP_CAM_CAMSV0 clock\n");
			return PTR_ERR(isp_clk.ISP_CAM_CAMSV0);
		}
		if (IS_ERR(isp_clk.ISP_CAM_CAMSV1)) {
			LOG_NOTICE("cannot get ISP_CAM_CAMSV1 clock\n");
			return PTR_ERR(isp_clk.ISP_CAM_CAMSV1);
		}
		if (IS_ERR(isp_clk.ISP_CAM_CAMSV2)) {
			LOG_NOTICE("cannot get ISP_CAM_CAMSV2 clock\n");
			return PTR_ERR(isp_clk.ISP_CAM_CAMSV2);
		}
		pm_runtime_enable(&pDev->dev);
#endif
		/*  */
		for (i = 0 ; i < ISP_IRQ_TYPE_AMOUNT; i++)
			init_waitqueue_head(&IspInfo.WaitQueueHead[i]);

#ifdef CONFIG_PM_WAKELOCKS
		wakeup_source_init(&isp_wake_lock, "isp_lock_wakelock");
#else
		wake_lock_init(&isp_wake_lock, WAKE_LOCK_SUSPEND, "isp_lock_wakelock");
#endif

		for (i = 0; i < ISP_IRQ_TYPE_AMOUNT; i++)
			tasklet_init(isp_tasklet[i].pIsp_tkt, isp_tasklet[i].tkt_cb, 0);

#if (ISP_BOTTOMHALF_WORKQ == 1)
		for (i = 0 ; i < ISP_IRQ_TYPE_AMOUNT; i++) {
			isp_workque[i].module = i;
			memset((void *)&(isp_workque[i].isp_bh_work), 0,
				sizeof(isp_workque[i].isp_bh_work));
			INIT_WORK(&(isp_workque[i].isp_bh_work), ISP_BH_Workqueue);
		}
#endif


		/* Init IspInfo*/
		spin_lock(&(IspInfo.SpinLockIspRef));
		IspInfo.UserCount = 0;
		spin_unlock(&(IspInfo.SpinLockIspRef));
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_0_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_1_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_2_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_3_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_4_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;
		IspInfo.IrqInfo.Mask[ISP_IRQ_TYPE_INT_CAMSV_5_ST][SIGNAL_INT] = INT_ST_MASK_CAMSV;

		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_0_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;
		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_1_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;
		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_2_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;
		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_3_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;
		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_4_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;
		IspInfo.IrqInfo.ErrMask[ISP_IRQ_TYPE_INT_CAMSV_5_ST][SIGNAL_INT]  = INT_ST_MASK_CAMSV_ERR;

		/* Init IrqCntInfo */
		for (i = 0; i < ISP_IRQ_TYPE_AMOUNT; i++) {
			for (j = 0; j < ISP_ISR_MAX_NUM; j++) {
				IspInfo.IrqCntInfo.m_err_int_cnt[i][j] = 0;
				IspInfo.IrqCntInfo.m_warn_int_cnt[i][j] = 0;
			}
			IspInfo.IrqCntInfo.m_err_int_mark[i] = 0;
			IspInfo.IrqCntInfo.m_warn_int_mark[i] = 0;

			IspInfo.IrqCntInfo.m_int_usec[i] = 0;
		}

	}

	dprintk(3, "- X. ISP driver probe.\n");

	return Ret;
}

/*******************************************************************************
 * Called when the device is being detached from the driver
 ********************************************************************************/
static int ISP_camsv_remove(struct platform_device *pDev)
{
	/*    struct resource *pRes;*/
	int IrqNum;
	int i;
	/*  */
	dprintk(3, "- E.");

	pm_runtime_disable(&pDev->dev);

	/* Release IRQ */
	disable_irq(IspInfo.IrqNum);
	IrqNum = platform_get_irq(pDev, 0);
	free_irq(IrqNum, NULL);

	/* kill tasklet */
	for (i = 0; i < ISP_IRQ_TYPE_AMOUNT; i++)
		tasklet_kill(isp_tasklet[i].pIsp_tkt);

	return 0;
}

static int ISP_camsv_suspend(
	struct platform_device *pDev,
	pm_message_t            Mesg
)
{
	unsigned int regVal;
	int IrqType, ret, module;
	char moduleName[128];

	unsigned int regTGSt, loopCnt;
	struct ISP_WAIT_IRQ_STRUCT waitirq;
	ktime_t             time;
	unsigned long long  sec = 0, m_sec = 0;
	unsigned long long  timeoutMs = 500000000;/*500ms*/

	ret = 0;
	module = -1;
	strncpy(moduleName, pDev->dev.of_node->name, 127);

	/* update device node count*/
	atomic_dec(&G_u4DevNodeCt);

/* Check clock counter instead of check IspInfo.UserCount
 *  for ensuring current clocks are on or off
 */
	spin_lock(&(IspInfo.SpinLockClock));
	if (!G_u4EnableClockCount) {
		spin_unlock(&(IspInfo.SpinLockClock));
		/* Only print cama log */
		if (strcmp(moduleName, IRQ_CAMSV_CB_TBL[ISP_IRQ_TYPE_INT_CAMSV_0_ST].device_name) == 0) {
			dprintk(3, "%s - X. UserCount=%d,wakelock:%d,devct:%d\n", moduleName,
				IspInfo.UserCount, G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
		} else if (IspInfo.UserCount != 0) {
			dprintk(3, "%s - X. UserCount=%d,G_u4EnableClockCount=0,wakelock:%d,devct:%d\n",
				moduleName, IspInfo.UserCount, G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
		}

		return ret;
	}
	spin_unlock(&(IspInfo.SpinLockClock));

	for (IrqType = 0; IrqType < ISP_IRQ_TYPE_AMOUNT; IrqType++) {
		if (strcmp(moduleName, IRQ_CAMSV_CB_TBL[IrqType].device_name) == 0)
			break;
	}

	switch (IrqType) {
	case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
		module = ISP_CAMSV0_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
		module = ISP_CAMSV1_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
		module = ISP_CAMSV2_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
		module = ISP_CAMSV3_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
		module = ISP_CAMSV4_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
		module = ISP_CAMSV5_IDX;
		break;
	case ISP_IRQ_TYPE_AMOUNT:
		LOG_NOTICE("dev name is not found (%s)", moduleName);
		break;
	default:
		/*don nothing*/
		break;
	}

	if (module < 0)
		goto EXIT;

	regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(module));
	/*LOG_DBG("%s: Rs_TG(0x%08x)\n", moduleName, regVal);*/

	if (regVal & 0x01) {
		dprintk(3, "%s_suspend,disable VF,wakelock:%d,clk:%d,devct:%d\n", moduleName,
			g_WaitLockCt, G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
		SuspnedRecord[module] = 1;
		/* disable VF */
		ISP_WR32(CAMSV_REG_TG_VF_CON(module), (regVal & (~0x01)));

		/* wait TG idle*/
		loopCnt = 3;
		waitirq.Type = IrqType;
		waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_WAIT;
		waitirq.EventInfo.Status = VS_INT_ST;
		waitirq.EventInfo.St_type = SIGNAL_INT;
		waitirq.EventInfo.Timeout = 0x100;
		waitirq.EventInfo.UserKey = 0x0;
		waitirq.bDumpReg = 0;

		do {
			regTGSt = (ISP_RD32(CAMSV_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
			if (regTGSt == 1)
				break;

			dprintk(3, "%s: wait 1VD (%d)\n", moduleName, loopCnt);
			ret = ISP_WaitIrq(&waitirq);
			/* first wait is clear wait, others are non-clear wait */
			waitirq.EventInfo.Clear = ISP_IRQ_CLEAR_NONE;
		} while (--loopCnt);

		if (-ERESTARTSYS == ret) {
			LOG_INF("%s: interrupt by system signal, wait idle\n", moduleName);
			/* timer*/
			time = ktime_get();
			m_sec = time;

			while (regTGSt != 1) {
				regTGSt = (ISP_RD32(CAMSV_REG_TG_INTER_ST(module)) & 0x00003F00) >> 8;
				/*timer*/
				time = ktime_get();
				sec = time;
				/* wait time>timeoutMs, break */
				if ((sec - m_sec) > timeoutMs)
					break;
			}
			if (regTGSt == 1)
				dprintk(3, "%s: wait idle done\n", moduleName);
			else
				dprintk(3, "%s: wait idle timeout(%lld)\n", moduleName, (sec - m_sec));
		}

/*backup: frame CNT
 * After VF enable, The frame count will be 0 at next VD;
 * if it has P1_DON after set vf disable, g_BkReg no need to add 1
 */
		regTGSt = ISP_RD32_TG_CAM_FRM_CNT(IrqType, module);
		g_BkReg[IrqType].CAM_TG_INTER_ST = regTGSt;
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(module));
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(module), (regVal & (~0x01)));
	} else {
		dprintk(3, "%s_suspend,wakelock:%d,clk:%d,devct:%d\n", moduleName, g_WaitLockCt,
			G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
		SuspnedRecord[module] = 0;
	}

EXIT:
	/* last dev node will disable clk "G_u4EnableClockCount" times */
	if (!atomic_read(&G_u4DevNodeCt)) {
		spin_lock(&(IspInfo.SpinLockClock));
		loopCnt = G_u4EnableClockCount;
		spin_unlock(&(IspInfo.SpinLockClock));

		dprintk(3, "%s - X. wakelock:%d, last dev node,disable clk:%d\n",
			moduleName, g_WaitLockCt, loopCnt);
		while (loopCnt > 0) {
			ISP_EnableClock(MFALSE);
			loopCnt--;
		}
	}

	return 0;
}

/*******************************************************************************
 *
 ********************************************************************************/
static int ISP_camsv_resume(struct platform_device *pDev)
{
	unsigned int regVal;
	int IrqType, ret, module;
	char moduleName[128];

	ret = 0;
	module = -1;
	strncpy(moduleName, pDev->dev.of_node->name, 127);

	/* update device node count*/
	atomic_inc(&G_u4DevNodeCt);

	if (IspInfo.UserCount == 0) {
		/* Only print cama log */
		if (strcmp(moduleName, IRQ_CAMSV_CB_TBL[ISP_IRQ_TYPE_INT_CAMSV_0_ST].device_name) == 0)
			dprintk(3, "%s - X. UserCount=0\n", moduleName);

		return 0;
	}

	for (IrqType = 0; IrqType < ISP_IRQ_TYPE_AMOUNT; IrqType++) {
		if (strcmp(moduleName, IRQ_CAMSV_CB_TBL[IrqType].device_name) == 0)
			break;
	}

	switch (IrqType) {
	case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
		module = ISP_CAMSV0_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
		module = ISP_CAMSV1_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
		module = ISP_CAMSV2_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
		module = ISP_CAMSV3_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
		module = ISP_CAMSV4_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
		module = ISP_CAMSV5_IDX;
		break;
	case ISP_IRQ_TYPE_AMOUNT:
		LOG_NOTICE("dev name is not found (%s)", moduleName);
		break;
	default:
		/*don nothing*/
		break;
	}

	if (module < 0)
		return ret;

	ISP_EnableClock(MTRUE);

	if (SuspnedRecord[module]) {
		dprintk(3, "%s_resume,enable VF,wakelock:%d,clk:%d,devct:%d\n", moduleName,
			g_WaitLockCt, G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
		SuspnedRecord[module] = 0;

		/*cmos*/
		regVal = ISP_RD32(CAMSV_REG_TG_SEN_MODE(module));
		ISP_WR32(CAMSV_REG_TG_SEN_MODE(module), (regVal | 0x01));
		/*vf*/
		regVal = ISP_RD32(CAMSV_REG_TG_VF_CON(module));
		ISP_WR32(CAMSV_REG_TG_VF_CON(module), (regVal | 0x01));
	} else {
		dprintk(3, "%s_resume,wakelock:%d,clk:%d,devct:%d\n", moduleName,
			g_WaitLockCt, G_u4EnableClockCount, atomic_read(&G_u4DevNodeCt));
	}

	return 0;
}

/*---------------------------------------------------------------------------*/
#ifdef CONFIG_PM
/*---------------------------------------------------------------------------*/
int ISP_camsv_pm_suspend(struct device *device)
{
	struct platform_device *pdev = to_platform_device(device);

	WARN_ON(pdev == NULL);

	/*pr_debug("calling %s()\n", __func__);*/

	return ISP_camsv_suspend(pdev, PMSG_SUSPEND);
}

int ISP_camsv_pm_resume(struct device *device)
{
	struct platform_device *pdev = to_platform_device(device);

	WARN_ON(pdev == NULL);

	/*pr_debug("calling %s()\n", __func__);*/

	return ISP_camsv_resume(pdev);
}

/*---------------------------------------------------------------------------*/
#else /*CONFIG_PM*/
/*---------------------------------------------------------------------------*/
#define ISP_pm_suspend NULL
#define ISP_pm_resume  NULL
#define ISP_pm_restore_noirq NULL
/*---------------------------------------------------------------------------*/
#endif /*CONFIG_PM*/
/*---------------------------------------------------------------------------*/

const struct dev_pm_ops ISP_camsv_pm_ops = {
	.suspend = ISP_camsv_pm_suspend,
	.resume = ISP_camsv_pm_resume,
	.freeze = ISP_camsv_pm_suspend,
	.thaw = ISP_camsv_pm_resume,
	.poweroff = ISP_camsv_pm_suspend,
	.restore = ISP_camsv_pm_resume,
};


/*******************************************************************************
 *
 ********************************************************************************/
static struct platform_driver IspCamSVDriver = {
	.probe   = ISP_camsv_probe,
	.remove  = ISP_camsv_remove,
	.suspend = ISP_camsv_suspend,
	.resume  = ISP_camsv_resume,
	.driver  = {
		.name  = ISP_DEV_NAME,
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = isp_camsv_of_ids,
#endif
#ifdef CONFIG_PM
		.pm     = &ISP_camsv_pm_ops,
#endif
	}
};

/*******************************************************************************
 *
 ********************************************************************************/

static int __init ISP_camsv_Init(void)
{
	int Ret = 0, i, j;
	void *tmp;
	struct device_node *node = NULL;

	/*  */
	LOG_INF("- E.");
#ifdef ENABLE_KEEP_ION_HANDLE
	/*  */
	mutex_init(&ion_client_mutex);
#endif
	/*  */
	atomic_set(&G_u4DevNodeCt, 0);
	/*  */
	Ret = platform_driver_register(&IspCamSVDriver);
	if ((Ret) < 0) {
		LOG_NOTICE("platform_driver_register fail");
		return Ret;
	}

	/* Use of_find_compatible_node() sensor registers from device tree */
	/* Don't use compatitble define in probe(). Otherwise, probe() of Seninf driver cannot be called. */
	#if (SMI_LARB_MMU_CTL == 1)
	do {
		char *comp_str = NULL;

		comp_str = kmalloc(64, GFP_KERNEL);
		if (comp_str == NULL) {
			LOG_NOTICE("kmalloc failed for finding compatible\n");
			break;
		}

		for (i = 0; i < ARRAY_SIZE(SMI_LARB_BASE); i++) {

			snprintf(comp_str, 64, "mediatek,smi_larb%d", i);
			LOG_INF("Finding SMI_LARB compatible: %s\n", comp_str);

			node = of_find_compatible_node(NULL, NULL, comp_str);
			if (!node) {
				LOG_NOTICE("find %s node failed!!!\n", comp_str);
				SMI_LARB_BASE[i] = 0;
				continue;
			}
			SMI_LARB_BASE[i] = of_iomap(node, 0);
			if (!SMI_LARB_BASE[i]) {
				LOG_NOTICE("unable to map SMI_LARB_BASE registers!!!\n");
				break;
			}
			LOG_INF("SMI_LARB%d_BASE: %p\n", i, SMI_LARB_BASE[i]);
		}

		/* if (comp_str) coverity: no need if, kfree is safe */
		kfree(comp_str);
	} while (0);
	#endif
	node = of_find_compatible_node(NULL, NULL, "mediatek,mmsys_config");
	if (!node) {
		LOG_NOTICE("find mmsys_config node failed!!!\n");
		return -ENODEV;
	}

	/* FIX-ME: linux-3.10 procfs API changed */
	//proc_create("driver/ispcamsv_reg", 0, NULL, &fcameraisp_proc_fops);
	//proc_create("driver/camsvio_reg", 0, NULL, &fcameraio_proc_fops);

	for (j = 0; j < ISP_IRQ_TYPE_AMOUNT; j++) {
		switch (j) {
		case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
		case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
		case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
		case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
		case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
		case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
			if (sizeof(struct ISP_RT_BUF_STRUCT) > ((RT_BUF_TBL_NPAGES) * PAGE_SIZE)) {
				i = 0;
				while (i < sizeof(struct ISP_RT_BUF_STRUCT))
					i += PAGE_SIZE;

				pBuf_kmalloc[j] = kmalloc(i + 2 * PAGE_SIZE, GFP_KERNEL);
				if ((pBuf_kmalloc[j]) == NULL) {
					LOG_NOTICE("mem not enough\n");
					return -ENOMEM;
				}
				memset(pBuf_kmalloc[j], 0x00, i);
				Tbl_RTBuf_MMPSize[j] = i;
			} else {
				pBuf_kmalloc[j] = kmalloc((RT_BUF_TBL_NPAGES + 2) * PAGE_SIZE, GFP_KERNEL);
				if ((pBuf_kmalloc[j]) == NULL) {
					LOG_NOTICE("mem not enough\n");
					return -ENOMEM;
				}
				memset(pBuf_kmalloc[j], 0x00, (RT_BUF_TBL_NPAGES + 2)*PAGE_SIZE);
				Tbl_RTBuf_MMPSize[j] = (RT_BUF_TBL_NPAGES + 2);

			}
			/* round it up to the page bondary */
			pTbl_RTBuf[j] = (int *)((((unsigned long)pBuf_kmalloc[j]) + PAGE_SIZE - 1) & PAGE_MASK);
			pstRTBuf[j] = (struct ISP_RT_BUF_STRUCT *)pTbl_RTBuf[j];
			pstRTBuf[j]->state = ISP_RTBC_STATE_INIT;
			break;
		default:
			pBuf_kmalloc[j] = NULL;
			pTbl_RTBuf[j] = NULL;
			Tbl_RTBuf_MMPSize[j] = 0;
			break;
		}
	}


	/* isr log */
	if (PAGE_SIZE < ((ISP_IRQ_TYPE_AMOUNT * NORMAL_STR_LEN * ((DBG_PAGE + INF_PAGE + ERR_PAGE) + 1))*LOG_PPNUM)) {
		i = 0;
		while (i < ((ISP_IRQ_TYPE_AMOUNT * NORMAL_STR_LEN * ((DBG_PAGE + INF_PAGE + ERR_PAGE) + 1))*LOG_PPNUM))
			i += PAGE_SIZE;

	} else {
		i = PAGE_SIZE;
	}
	pLog_kmalloc = kmalloc(i, GFP_KERNEL);
	if ((pLog_kmalloc) == NULL) {
		LOG_NOTICE("mem not enough\n");
		return -ENOMEM;
	}
	memset(pLog_kmalloc, 0x00, i);
	tmp = pLog_kmalloc;
	for (i = 0; i < LOG_PPNUM; i++) {
		for (j = 0; j < ISP_IRQ_TYPE_AMOUNT; j++) {
			gSvLog[j]._str[i][_LOG_DBG] = (char *)tmp;
			/* tmp = (void*) ((unsigned int)tmp + (NORMAL_STR_LEN*DBG_PAGE)); */
			tmp = (void *)((char *)tmp + (NORMAL_STR_LEN * DBG_PAGE));
			gSvLog[j]._str[i][_LOG_INF] = (char *)tmp;
			/* tmp = (void*) ((unsigned int)tmp + (NORMAL_STR_LEN*INF_PAGE)); */
			tmp = (void *)((char *)tmp + (NORMAL_STR_LEN * INF_PAGE));
			gSvLog[j]._str[i][_LOG_ERR] = (char *)tmp;
			/* tmp = (void*) ((unsigned int)tmp + (NORMAL_STR_LEN*ERR_PAGE)); */
			tmp = (void *)((char *)tmp + (NORMAL_STR_LEN * ERR_PAGE));
		}
		/* tmp = (void*) ((unsigned int)tmp + NORMAL_STR_LEN); //log buffer ,in case of overflow */
		tmp = (void *)((char *)tmp + NORMAL_STR_LEN);  /* log buffer ,in case of overflow */
	}
	/* mark the pages reserved , FOR MMAP*/
	for (j = 0; j < ISP_IRQ_TYPE_AMOUNT; j++) {
		if (pTbl_RTBuf[j] != NULL) {
			for (i = 0; i < Tbl_RTBuf_MMPSize[j] * PAGE_SIZE; i += PAGE_SIZE)
				SetPageReserved(virt_to_page(((unsigned long)pTbl_RTBuf[j]) + i));

		}
	}

	for (i = 0; i < ISP_DEV_NODE_NUM; i++)
		SuspnedRecord[i] = 0;

	LOG_INF("- E. Ret: %d.", Ret);
	return Ret;
}

/*******************************************************************************
 *
 ********************************************************************************/
static void __exit ISP_camsv_Exit(void)
{
	int i, j;

	LOG_INF("- B.");
	/*  */
	platform_driver_unregister(&IspCamSVDriver);
	/*  */

	for (j = 0; j < ISP_IRQ_TYPE_AMOUNT; j++) {
		if (pTbl_RTBuf[j] != NULL) {
			/* unreserve the pages */
			for (i = 0; i < Tbl_RTBuf_MMPSize[j] * PAGE_SIZE; i += PAGE_SIZE)
				ClearPageReserved(virt_to_page(((unsigned long)pTbl_RTBuf[j]) + i));

			/* free the memory areas */
			kfree(pBuf_kmalloc[j]);
		}
	}

	/* free the memory areas */
	kfree(pLog_kmalloc);

	LOG_INF("- E.");

}

static void IRQ_INT_ERR_CHECK_CAM(unsigned int WarnStatus, unsigned int ErrStatus,
							unsigned int warnTwo, enum ISP_CAMSV_IRQ_TYPE_ENUM module)
{
	#if 1
	/* ERR print */
	if (ErrStatus) {
		switch (module) {
		case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_0_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_0_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_0_ST].ispIntErr;
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV0:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_1_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_1_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_1_ST].ispIntErr;

			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV1:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_2_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_2_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_2_ST].ispIntErr;

			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV2:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_3_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_3_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_3_ST].ispIntErr;

			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV3:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_4_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_4_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_4_ST].ispIntErr;
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV4:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
			g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_5_ST].ispIntErr |= (ErrStatus|WarnStatus);
			g_ISPIntStatus_SMI[ISP_IRQ_TYPE_INT_CAMSV_5_ST].ispIntErr =
				g_ISPIntStatus[ISP_IRQ_TYPE_INT_CAMSV_5_ST].ispIntErr;
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_ERR,
				"CAMSV5:int_err:0x%x_0x%x\n", WarnStatus, ErrStatus);
			break;
		default:
			break;
		}
	}
	#endif
}

#if (TIMESTAMP_QUEUE_EN == 1)
static void ISP_GetDmaPortsStatus(enum ISP_DEV_NODE_ENUM reg_module, unsigned int *DmaPortsStats)
{
	unsigned int dma_en = ISP_RD32(CAM_REG_CTL_DMA_EN(reg_module));

	DmaPortsStats[_camsv_imgo_] = ((dma_en & 0x01) ? 1 : 0);
}

static enum CAM_FrameST Irq_CAM_SttFrameStatus(
					enum ISP_DEV_NODE_ENUM module,
					enum ISP_IRQ_TYPE_ENUM irq_mod,
					unsigned int dma_id,
					unsigned int delayCheck)
{
	static const int dma_arry_map[_camsv_max_] = {
		-1, /* _camsv_imgo_*/
	};

	unsigned int     dma_en;
	union FBC_CTRL_1  fbc_ctrl1;
	union FBC_CTRL_2  fbc_ctrl2;
	bool       bQueMode = MFALSE;
	unsigned int     product = 1;
	/* TSTP_V3 unsigned int     frmPeriod = 1; */

	switch (module) {
	case ISP_CAM_A_IDX:
	case ISP_CAM_B_IDX:
	case ISP_CAM_C_IDX:
		if (dma_id >= _camsv_max_) {
			LOG_NOTICE("LINE_%d ERROR: unsupported module:0x%x dma:%d\n", __LINE__, module, dma_id);
			return CAM_FST_DROP_FRAME;
		}
		if (dma_arry_map[dma_id] < 0) {
			LOG_NOTICE("LINE_%d ERROR: unsupported module:0x%x dma:%d\n", __LINE__, module, dma_id);
			return CAM_FST_DROP_FRAME;
		}
		break;
	default:
		LOG_NOTICE("LINE_%d ERROR: unsupported module:0x%x dma:%d\n", __LINE__, module, dma_id);
		return CAM_FST_DROP_FRAME;
	}

	fbc_ctrl1.Raw = 0x0;
	fbc_ctrl2.Raw = 0x0;

	dma_en = ISP_RD32(CAM_REG_CTL_DMA_EN(module));

	if (_aao_ == dma_id) {
		if (dma_en & 0x20) {
			fbc_ctrl1.Raw = ISP_RD32(CAM_REG_FBC_AAO_CTL1(module));
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_AAO_CTL2(module));
		}
	}

	if (_afo_ == dma_id) {
		if (dma_en & 0x8) {
			fbc_ctrl1.Raw = ISP_RD32(CAM_REG_FBC_AFO_CTL1(module));
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_AFO_CTL2(module));
		}
	}

	if (_pdo_ == dma_id) {
		if (dma_en & 0x400) {
			fbc_ctrl1.Raw = ISP_RD32(CAM_REG_FBC_PDO_CTL1(module));
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_PDO_CTL2(module));
		}
	}

	if (_flko_ == dma_id) {
		if (dma_en & 0x2000) {
			fbc_ctrl1.Raw = ISP_RD32(CAM_REG_FBC_FLKO_CTL1(module));
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_FLKO_CTL2(module));
		}
	}

	if (_pso_ == dma_id) {
		if (dma_en & 0x40) {
			fbc_ctrl1.Raw = ISP_RD32(CAM_REG_FBC_PSO_CTL1(module));
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_PSO_CTL2(module));
		}
	}

	bQueMode = fbc_ctrl1.Bits.FBC_MODE;

	if (bQueMode) {
		if (fbc_ctrl1.Raw != 0) {
			product *= fbc_ctrl2.Bits.FBC_CNT;

			if (product == 0)
				return CAM_FST_DROP_FRAME;
		} else
			return CAM_FST_DROP_FRAME;
	} else {
		if (fbc_ctrl1.Raw != 0) {

			product *= (fbc_ctrl1.Bits.FBC_NUM - fbc_ctrl2.Bits.FBC_CNT);

			if (product == 0)
				return CAM_FST_DROP_FRAME;

		} else
			return CAM_FST_DROP_FRAME;
	}

	if (product == 1)
		return CAM_FST_LAST_WORKING_FRAME;
	else
		return CAM_FST_NORMAL;

}

static int32_t ISP_PushBufTimestamp(unsigned int module,
		unsigned int dma_id, unsigned int sec, unsigned int usec, unsigned int frmPeriod)
{
	unsigned int wridx = 0;
	union FBC_CTRL_2 fbc_ctrl2;
	enum ISP_DEV_NODE_ENUM reg_module;

	fbc_ctrl2.Raw = 0x0;

	switch (module) {
	case ISP_IRQ_TYPE_INT_CAM_A_ST:
		reg_module = ISP_CAM_A_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAM_B_ST:
		reg_module = ISP_CAM_B_IDX;
		break;
	case ISP_IRQ_TYPE_INT_CAM_C_ST:
		reg_module = ISP_CAM_C_IDX;
		break;
	default:
		LOG_NOTICE("Unsupport module:x%x\n", module);
		return -EFAULT;
	}

	switch (module) {
	case ISP_IRQ_TYPE_INT_CAM_A_ST:
	case ISP_IRQ_TYPE_INT_CAM_B_ST:
	case ISP_IRQ_TYPE_INT_CAM_C_ST:
		switch (dma_id) {
		case _camsv_imgo_:
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_IMGO_CTL2(reg_module));
			break;
		default:
			LOG_NOTICE("Unsupport dma:x%x\n", dma_id);
			return -EFAULT;
		}
		break;
	default:
		return -EFAULT;
	}

	if (frmPeriod > 1)
		fbc_ctrl2.Bits.WCNT = (fbc_ctrl2.Bits.WCNT / frmPeriod) * frmPeriod;

	if (((fbc_ctrl2.Bits.WCNT + frmPeriod) & 63) ==
		IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt) {
		IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
			"Cam:%d dma:%d ignore push wcnt_%d_%d\n",
			module, dma_id, IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt,
			fbc_ctrl2.Bits.WCNT);
		return 0;
	}

	wridx = IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex;

	IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx].sec = sec;
	IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx].usec = usec;

	if (IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex >= (ISP_TIMESTPQ_DEPTH-1))
		IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex = 0;
	else
		IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex++;

	IspInfo.TstpQInfo[module].Dmao[dma_id].TotalWrCnt++;

	/* Update WCNT for patch timestamp when SOF ISR missing */
	IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt =
		((IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt + 1) & 0x3F);

	return 0;
}

static int32_t ISP_PopBufTimestamp(unsigned int module, unsigned int dma_id, struct S_START_T *pTstp)
{
	switch (module) {
	case ISP_IRQ_TYPE_INT_CAM_A_ST:
	case ISP_IRQ_TYPE_INT_CAM_B_ST:
	case ISP_IRQ_TYPE_INT_CAM_C_ST:
		switch (dma_id) {
		case _camsv_imgo_:
			break;
		default:
			LOG_NOTICE("Unsupport dma:x%x\n", dma_id);
			return -EFAULT;
		}
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
		switch (dma_id) {
		case _camsv_imgo_:
			break;
		default:
			LOG_NOTICE("Unsupport dma:x%x\n", dma_id);
			return -EFAULT;
		}
		break;
	default:
		LOG_NOTICE("Unsupport module:x%x\n", module);
		return -EFAULT;
	}

	if (pTstp)
		*pTstp =
		IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[IspInfo.TstpQInfo[module].Dmao[dma_id].RdIndex];

	if (IspInfo.TstpQInfo[module].Dmao[dma_id].RdIndex >= (ISP_TIMESTPQ_DEPTH-1))
		IspInfo.TstpQInfo[module].Dmao[dma_id].RdIndex = 0;
	else
		IspInfo.TstpQInfo[module].Dmao[dma_id].RdIndex++;

	IspInfo.TstpQInfo[module].Dmao[dma_id].TotalRdCnt++;

	return 0;
}


static int32_t ISP_WaitTimestampReady(unsigned int module, unsigned int dma_id)
{
	unsigned int _timeout = 0;
	unsigned int wait_cnt = 0;

	if (IspInfo.TstpQInfo[module].Dmao[dma_id].TotalWrCnt > IspInfo.TstpQInfo[module].Dmao[dma_id].TotalRdCnt)
		return 0;

	LOG_INF("Wait module:%d dma:%d timestamp ready W/R:%d/%d\n", module, dma_id,
		(unsigned int)IspInfo.TstpQInfo[module].Dmao[dma_id].TotalWrCnt,
		(unsigned int)IspInfo.TstpQInfo[module].Dmao[dma_id].TotalRdCnt);

	for (wait_cnt = 3; wait_cnt > 0; wait_cnt--) {
		_timeout = wait_event_interruptible_timeout(
			IspInfo.WaitQueueHead[module],
			(IspInfo.TstpQInfo[module].Dmao[dma_id].TotalWrCnt >
				IspInfo.TstpQInfo[module].Dmao[dma_id].TotalRdCnt),
			ISP_MsToJiffies(2000));
		/* check if user is interrupted by system signal */
		if ((_timeout != 0) && (!(IspInfo.TstpQInfo[module].Dmao[dma_id].TotalWrCnt >
				IspInfo.TstpQInfo[module].Dmao[dma_id].TotalRdCnt))) {
			LOG_INF("interrupted by system signal, return value(%d)\n", _timeout);
			return -ERESTARTSYS;
		}

		if (_timeout > 0)
			break;

		LOG_INF("WARNING: cam:%d dma:%d wait left count %d\n", module, dma_id, wait_cnt);
	}
	if (wait_cnt == 0) {
		LOG_NOTICE("ERROR: cam:%d dma:%d wait timestamp timeout!!!\n", module, dma_id);
		return -EFAULT;
	}

	return 0;
}

static int32_t ISP_CompensateMissingSofTime(enum ISP_DEV_NODE_ENUM reg_module,
			unsigned int module, unsigned int dma_id, unsigned int sec,
			unsigned int usec, unsigned int frmPeriod)
{
	union FBC_CTRL_2  fbc_ctrl2;
	unsigned int     delta_wcnt = 0, wridx = 0, wridx_prev1 = 0, wridx_prev2 = 0, i = 0;
	unsigned int     delta_time = 0, max_delta_time = 0;
	struct S_START_T   time_prev1, time_prev2;
	bool dmao_mask = MFALSE;/*To shrink error log, only rrzo print error log*/
	/*
	 * Patch timestamp and WCNT base on current HW WCNT and
	 * previous SW WCNT value, and calculate difference
	 */

	fbc_ctrl2.Raw = 0;

	switch (module) {
	case ISP_IRQ_TYPE_INT_CAM_A_ST:
	case ISP_IRQ_TYPE_INT_CAM_B_ST:
	case ISP_IRQ_TYPE_INT_CAM_C_ST:
		switch (dma_id) {
		case _imgo_:
			fbc_ctrl2.Raw = ISP_RD32(CAM_REG_FBC_IMGO_CTL2(reg_module));
			break;
		default:
			LOG_NOTICE("Unsupport dma:x%x\n", dma_id);
			return -EFAULT;
		}
		break;
	case ISP_IRQ_TYPE_INT_CAMSV_0_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_1_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_2_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_3_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_4_ST:
	case ISP_IRQ_TYPE_INT_CAMSV_5_ST:
	default:
		LOG_NOTICE("Unsupport module:x%x\n", module);
		return -EFAULT;
	}

	if (frmPeriod > 1)
		fbc_ctrl2.Bits.WCNT = (fbc_ctrl2.Bits.WCNT / frmPeriod) * frmPeriod;

	if (((fbc_ctrl2.Bits.WCNT + frmPeriod) & 63) ==
		IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt) {
		if (dmao_mask)
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
				"Cam:%d dma:%d ignore compensate wcnt_%d_%d\n",
				module, dma_id, IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt,
				fbc_ctrl2.Bits.WCNT);
		return 0;
	}

	if (IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt > fbc_ctrl2.Bits.WCNT)
		delta_wcnt = fbc_ctrl2.Bits.WCNT + 64 - IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt;
	else
		delta_wcnt = fbc_ctrl2.Bits.WCNT - IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt;

	if (delta_wcnt > 255) {
		if (dmao_mask)
			LOG_NOTICE("ERROR: Cam:%d dma:%d WRONG WCNT:%d_%d_%d\n",
				module, dma_id, delta_wcnt,
				IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt, fbc_ctrl2.Bits.WCNT);
		return -EFAULT;
	} else if (delta_wcnt > 6) {
		if (dmao_mask)
			LOG_NOTICE("WARNING: Cam:%d dma:%d SUSPICIOUS WCNT:%d_%d_%d\n",
				module, dma_id, delta_wcnt,
				IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt, fbc_ctrl2.Bits.WCNT);
	} else if (delta_wcnt == 0) {
		return 0;
	}

	/* delta_wcnt *= frmPeriod; */

	/* Patch missing SOF timestamp */
	wridx = IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex;
	wridx_prev1 = (wridx == 0) ? (ISP_TIMESTPQ_DEPTH - 1) : (wridx - 1);
	wridx_prev2 = (wridx_prev1 == 0) ? (ISP_TIMESTPQ_DEPTH - 1) : (wridx_prev1 - 1);

	time_prev1.sec = IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx_prev1].sec;
	time_prev1.usec = IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx_prev1].usec;

	time_prev2.sec = IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx_prev2].sec;
	time_prev2.usec = IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[wridx_prev2].usec;

	if ((sec > time_prev1.sec) ||
		((sec == time_prev1.sec) && (usec > time_prev1.usec))) {
		max_delta_time = ((sec - time_prev1.sec)*1000000 + usec) - time_prev1.usec;
	} else {
		if (dmao_mask)
			LOG_NOTICE("ERROR: Cam:%d dma:%d current timestamp: cur: %d.%06d prev1: %d.%06d\n",
				module, dma_id, sec, usec, time_prev1.sec, time_prev1.usec);
		max_delta_time = 0;
	}

	if ((time_prev1.sec > time_prev2.sec) ||
		((time_prev1.sec == time_prev2.sec) && (time_prev1.usec > time_prev2.usec)))
		delta_time = ((time_prev1.sec - time_prev2.sec)*1000000 + time_prev1.usec) - time_prev2.usec;
	else {
		if (dmao_mask)
			LOG_NOTICE("ERROR: Cam:%d dma:%d previous timestamp: prev1: %d.%06d prev2: %d.%06d\n",
				module, dma_id, time_prev1.sec, time_prev1.usec, time_prev2.sec, time_prev2.usec);
		delta_time = 0;
	}

	if (delta_time > (max_delta_time / delta_wcnt)) {
		if (dmao_mask)
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
				"WARNING: Cam:%d dma:%d delta time too large: cur %dus max %dus patch wcnt: %d\n",
				module, dma_id, delta_time, max_delta_time, delta_wcnt);
		delta_time = max_delta_time / delta_wcnt;
	}

	for (i = 0; i < delta_wcnt; i++) {
		time_prev1.usec += delta_time;
		while (time_prev1.usec >= 1000000) {
			time_prev1.usec -= 1000000;
			time_prev1.sec++;
		}
		/* WCNT will be increase in this API */
		ISP_PushBufTimestamp(module, dma_id, time_prev1.sec, time_prev1.usec, frmPeriod);
	}

	if (dmao_mask)
		IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
			"Cam:%d dma:%d wcnt:%d_%d_%d T:%d.%06d_.%06d_%d.%06d\n",
			module, dma_id, delta_wcnt, IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt,
			fbc_ctrl2.Bits.WCNT, sec, usec, delta_time, time_prev1.sec, time_prev1.usec);

	if (IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt != fbc_ctrl2.Bits.WCNT) {
		if (dmao_mask)
			LOG_NOTICE("ERROR: Cam:%d dma:%d strange WCNT SW_HW: %d_%d\n",
				module, dma_id, IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt,
				fbc_ctrl2.Bits.WCNT);
		IspInfo.TstpQInfo[module].Dmao[dma_id].PrevFbcWCnt = fbc_ctrl2.Bits.WCNT;
	}

	return 0;
}

#if (TSTMP_SUBSAMPLE_INTPL == 1)
static int32_t ISP_PatchTimestamp(unsigned int module, unsigned int dma_id, unsigned int frmPeriod,
		unsigned long long refTimestp, unsigned long long prevTimestp)
{
	unsigned long long prev_tstp = prevTimestp, cur_tstp = refTimestp;
	unsigned int target_wridx = 0, curr_wridx = 0, frm_dt = 0, last_frm_dt = 0, i = 1;

	/* Only sub-sample case needs patch */
	if (frmPeriod <= 1)
		return 0;

	curr_wridx = IspInfo.TstpQInfo[module].Dmao[dma_id].WrIndex;

	if (curr_wridx < frmPeriod)
		target_wridx = (curr_wridx + ISP_TIMESTPQ_DEPTH - frmPeriod);
	else
		target_wridx = curr_wridx - frmPeriod;

	frm_dt = (((unsigned int)(cur_tstp - prev_tstp)) / frmPeriod);
	last_frm_dt = ((cur_tstp - prev_tstp) - frm_dt*(frmPeriod-1));

	if (frm_dt == 0)
		LOG_INF("WARNING: timestamp delta too small: %d\n", (int)(cur_tstp - prev_tstp));

	i = 0;
	while (target_wridx != curr_wridx) {

		if (i > frmPeriod) {
			LOG_NOTICE("Error: too many intpl in sub-sample period %d_%d\n", target_wridx, curr_wridx);
			return -EFAULT;
		}

		IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[target_wridx].usec += (frm_dt * i);

		while (IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[target_wridx].usec >= 1000000) {

			IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[target_wridx].usec -= 1000000;
			IspInfo.TstpQInfo[module].Dmao[dma_id].TimeQue[target_wridx].sec++;
		}

		i++;
		target_wridx++; /* patch from 2nd time */
		if (target_wridx >= ISP_TIMESTPQ_DEPTH)
			target_wridx = 0;
	}

	return 0;
}
#endif

#endif

irqreturn_t ISP_CAMSV_Irq_CAMSV_0(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_0_ST, ISP_CAMSV0_IDX, "CAMSV0", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV_1(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_1_ST, ISP_CAMSV1_IDX, "CAMSV1", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV_2(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_2_ST, ISP_CAMSV2_IDX, "CAMSV2", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV_3(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_3_ST, ISP_CAMSV3_IDX, "CAMSV3", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV_4(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_4_ST, ISP_CAMSV4_IDX, "CAMSV4", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV_5(int  Irq, void *DeviceId)
{
	return ISP_CAMSV_Irq_CAMSV(ISP_IRQ_TYPE_INT_CAMSV_5_ST, ISP_CAMSV5_IDX, "CAMSV5", DeviceId);
}

irqreturn_t ISP_CAMSV_Irq_CAMSV(enum ISP_CAMSV_IRQ_TYPE_ENUM irq_module,
	enum ISP_CAMSV_DEV_NODE_ENUM cam_idx, const char *str, void *DeviceId)
{
	unsigned int module = irq_module;
	unsigned int reg_module = cam_idx;
	unsigned int i, IrqStatus, ErrStatus, time_stamp, cur_v_cnt = 0;
	unsigned int IrqEnableOrig, IrqEnableNew;
	static int counter_isr;
	union FBC_CTRL_1 fbc_ctrl1[2];
	/* */
	union FBC_CTRL_2 fbc_ctrl2[2];

	struct timeval time_frmb;
	unsigned long long  sec = 0;
	unsigned long       usec = 0;
	ktime_t             time;

	struct camsv_device *camsv_d = DeviceId;

	counter_isr = 0;
	/* Avoid touch hwmodule when clock is disable. DEVAPC will moniter this kind of err */
	if (G_u4EnableClockCount == 0)
		return IRQ_HANDLED;

	/*  */
	sec = cpu_clock(0);     /* ns */
	do_div(sec, 1000);    /* usec */
	usec = do_div(sec, 1000000);    /* sec and usec */
	time_frmb.tv_usec = usec;
	time_frmb.tv_sec = sec;

	#if (ISP_BOTTOMHALF_WORKQ == 1)
	gSvLog[module]._lastIrqTime.sec = sec;
	gSvLog[module]._lastIrqTime.usec = usec;
	#endif

	spin_lock(&(IspInfo.SpinLockIrq[module]));
	IrqStatus = ISP_RD32(CAMSV_REG_INT_STATUS(reg_module));
	spin_unlock(&(IspInfo.SpinLockIrq[module]));

	if ((counter_isr%30) == 0) {
		dprintk(3, "u4HwModule %d, vbq %p\n",
			camsv_d->camsv_module[cam_idx-ISP_CAMSV0_IDX].camsv_port_input.u4HwModule,
			&camsv_d->camsv_module[cam_idx-ISP_CAMSV0_IDX].vbq);
		dprintk(3, "%s: irq_module %d, cam_idx %d\n", __func__, irq_module, cam_idx);
		dprintk(3, "IrqStatus %x, time %ld.%ld\n", IrqStatus, time_frmb.tv_sec, time_frmb.tv_usec);
	}
	counter_isr++;

	ErrStatus = IrqStatus & IspInfo.IrqInfo.ErrMask[module][SIGNAL_INT];
	IrqStatus = IrqStatus & IspInfo.IrqInfo.Mask[module][SIGNAL_INT];

/* Check ERR/WRN ISR times, if it occur too frequently, mark it for avoding keep enter ISR
 * It will happen KE
 */
	for (i = 0; i < ISP_ISR_MAX_NUM; i++) {
		/* Only check irq that un marked yet */
		if (!(IspInfo.IrqCntInfo.m_err_int_mark[module] & (1 << i))) {

			if (ErrStatus & (1 << i))
				IspInfo.IrqCntInfo.m_err_int_cnt[module][i]++;

			if (usec - IspInfo.IrqCntInfo.m_int_usec[module] <
				INT_ERR_WARN_TIMER_THREAS) {
				if (IspInfo.IrqCntInfo.m_err_int_cnt[module][i] >=
					INT_ERR_WARN_MAX_TIME)
					IspInfo.IrqCntInfo.m_err_int_mark[module] |= (1 << i);

			} else {
				IspInfo.IrqCntInfo.m_int_usec[module] = usec;
				IspInfo.IrqCntInfo.m_err_int_cnt[module][i] = 0;
			}
		}

	}

	spin_lock(&(IspInfo.SpinLockIrq[module]));
	IrqEnableOrig = ISP_RD32(CAMSV_REG_INT_EN(reg_module));
	spin_unlock(&(IspInfo.SpinLockIrq[module]));

	dprintk(4, "IrqEnableOrig %x, ErrStatus %x, IrqStatus %x\n", IrqEnableOrig, ErrStatus, IrqStatus);

	IrqEnableNew = IrqEnableOrig &
		~(IspInfo.IrqCntInfo.m_err_int_mark[module]);
	ISP_WR32(CAMSV_REG_INT_EN(reg_module), IrqEnableNew);
	/*  */
	IRQ_INT_ERR_CHECK_CAM(0, ErrStatus, 0, module);

	fbc_ctrl1[0].Raw = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(reg_module));
	fbc_ctrl2[0].Raw = ISP_RD32(CAMSV_REG_FBC_IMGO_CTL2(reg_module));
	time_stamp       = ISP_RD32(CAMSV_REG_TG_TIME_STAMP(reg_module));

	dprintk(4, "time_stamp %d fbc_ctrl(1 %x, 2 %x)\n", time_stamp, fbc_ctrl1[0].Raw, fbc_ctrl2[0].Raw);

	/* sof , done order chech . */
	if ((IrqStatus & SV_HW_PASS1_DON_ST) || (IrqStatus & SV_SOF_INT_ST))
		/*cur_v_cnt = ((ISP_RD32(CAMSV_REG_TG_INTER_ST(reg_module)) & 0x00FF0000) >> 16);*/
		cur_v_cnt = ISP_RD32_TG_CAM_FRM_CNT(module, reg_module);

	if ((IrqStatus & SV_HW_PASS1_DON_ST) && (IrqStatus & SV_SOF_INT_ST)) {
		if (cur_v_cnt != sof_count[module])
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
				"isp sof_don block, %d_%d\n", cur_v_cnt, sof_count[module]);
	}

	dprintk(4, "cur_v_cnt %d\n", cur_v_cnt);

	spin_lock(&(IspInfo.SpinLockIrq[module]));
	if (IrqStatus & SV_SW_PASS1_DON_ST) {
		sec = cpu_clock(0);     /* ns */
		do_div(sec, 1000);    /* usec */
		usec = do_div(sec, 1000000);    /* sec and usec */
		/* update pass1 done time stamp for eis user(need match with the time stamp in image header) */
		IspInfo.IrqInfo.LastestSigTime_usec[module][10] = (unsigned int)(usec);
		IspInfo.IrqInfo.LastestSigTime_sec[module][10] = (unsigned int)(sec);

		if (IspInfo.DebugMask & ISP_DBG_INT) {
			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
				"%s P1_DON_%d(0x%08x_0x%08x) stamp[0x%08x]\n",
				str,
				(sof_count[module]) ?
				(sof_count[module] - 1) : (sof_count[module]),
				(unsigned int)(fbc_ctrl1[0].Raw), (unsigned int)(fbc_ctrl2[0].Raw),
				time_stamp);
		}

		/* for dbg log only */
		if (pstRTBuf[module]->ring_buf[_camsv_imgo_].active)
			pstRTBuf[module]->ring_buf[_camsv_imgo_].img_cnt = sof_count[module];

	}

	if (IrqStatus & SV_SOF_INT_ST) {
		time = ktime_get();     /* ns */
		sec = time;
		do_div(sec, 1000);    /* usec */
		usec = do_div(sec, 1000000);    /* sec and usec */

		if (IspInfo.DebugMask & ISP_DBG_INT) {
			static unsigned int m_sec = 0, m_usec;

			if (g1stSof[module]) {
				m_sec = sec;
				m_usec = usec;
				gSTime[module].sec = sec;
				gSTime[module].usec = usec;
			}

			IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF,
				"%s P1_SOF_%d_%d(0x%08x_0x%08x,0x%08x),int_us:0x%08x, stamp[0x%08x]\n",
				str,
				sof_count[module], cur_v_cnt,
				(unsigned int)(ISP_RD32(CAMSV_REG_FBC_IMGO_CTL1(reg_module))),
				(unsigned int)(ISP_RD32(CAMSV_REG_FBC_IMGO_CTL2(reg_module))),
				ISP_RD32(CAMSV_REG_IMGO_BASE_ADDR(reg_module)),
				(unsigned int)((sec * 1000000 + usec) - (1000000 * m_sec + m_usec)),
				time_stamp);
			/* keep current time */
			m_sec = sec;
			m_usec = usec;

			/* dbg information only */
			if (cur_v_cnt != ((ISP_RD32(CAMSV_REG_TG_INTER_ST(reg_module)) & 0x00FF0000) >> 16))
				IRQ_LOG_KEEPER(module, m_CurrentPPB, _LOG_INF, "SW ISR right on next hw p1_done\n");

		}

		/* update SOF time stamp for eis user(need match with the time stamp in image header) */
		IspInfo.IrqInfo.LastestSigTime_usec[module][12] = (unsigned int)(sec);
		IspInfo.IrqInfo.LastestSigTime_sec[module][12] = (unsigned int)(usec);

		/* sw sof counter */
		sof_count[module]++;
		/* for match vsync cnt */
		if (sof_count[module] > 255)
			sof_count[module] -= 256;

		g1stSof[module] = MFALSE;
	}

	for (i = 0; i < IRQ_USER_NUM_MAX; i++) {
		/* 1. update interrupt status to all users */
		IspInfo.IrqInfo.Status[module][SIGNAL_INT][i] |= IrqStatus;

		/* 2. update signal time and passed by signal count */
		if (IspInfo.IrqInfo.MarkedFlag[module][SIGNAL_INT][i] & IspInfo.IrqInfo.Mask[module][SIGNAL_INT]) {
			unsigned int cnt = 0, tmp = IrqStatus;

			while (tmp) {
				if (tmp & 0x1) {
					IspInfo.IrqInfo.LastestSigTime_usec[module][cnt] =
						(unsigned int)time_frmb.tv_usec;
					IspInfo.IrqInfo.LastestSigTime_sec[module][cnt] =
						(unsigned int) time_frmb.tv_sec;
					IspInfo.IrqInfo.PassedBySigCnt[module][cnt][i]++;
				}
				tmp = tmp >> 1;
				cnt++;
			}
		} else {
		/* no any interrupt is not marked and  in read mask in this irq type*/
		}
	}

	//V4L2 buffer done
	/* SW PASS1 done , do deq buffer. */
	if ((IrqStatus & SV_SW_PASS1_DON_ST) /*|| (IrqStatus & SV_HW_PASS1_DON_ST)*/) {
		camsv_buffer_done(&camsv_d->camsv_module[reg_module-ISP_CAMSV0_IDX]);
		camsv_queue_event_sof(&camsv_d->camsv_module[reg_module-ISP_CAMSV0_IDX]);
	}

	spin_unlock(&(IspInfo.SpinLockIrq[module]));
	/*  */
	wake_up_interruptible(&IspInfo.WaitQueueHead[module]);

	/* dump log, use tasklet */
	if (IrqStatus & (SV_SOF_INT_ST | SV_SW_PASS1_DON_ST | SV_VS1_ST)) {
		#if (ISP_BOTTOMHALF_WORKQ == 1)
		schedule_work(&isp_workque[module].isp_bh_work);
		#else
		tasklet_schedule(isp_tasklet[module].pIsp_tkt);
		#endif
	}

	return IRQ_HANDLED;
}


/*******************************************************************************
 *
 ********************************************************************************/
static void SMI_INFO_DUMP(enum ISP_CAMSV_IRQ_TYPE_ENUM irq_module)
{

}

static void ISP_TaskletFunc_SV_0(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_0_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_0_ST);
}

static void ISP_TaskletFunc_SV_1(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_1_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_1_ST);

}

static void ISP_TaskletFunc_SV_2(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_2_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_2_ST);

}

static void ISP_TaskletFunc_SV_3(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_3_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_3_ST);

}

static void ISP_TaskletFunc_SV_4(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_4_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_4_ST);

}

static void ISP_TaskletFunc_SV_5(unsigned long data)
{
	IRQ_LOG_PRINTER(ISP_IRQ_TYPE_INT_CAMSV_5_ST, m_CurrentPPB, _LOG_INF);
	SMI_INFO_DUMP(ISP_IRQ_TYPE_INT_CAMSV_5_ST);

}

#if (ISP_BOTTOMHALF_WORKQ == 1)
static void ISP_BH_Workqueue(struct work_struct *pWork)
{
	struct IspWorkqueTable *pWorkTable = container_of(pWork, struct IspWorkqueTable, isp_bh_work);

	IRQ_LOG_PRINTER(pWorkTable->module, m_CurrentPPB, _LOG_ERR);
	IRQ_LOG_PRINTER(pWorkTable->module, m_CurrentPPB, _LOG_INF);
}
#endif

/*******************************************************************************
 *
 ********************************************************************************/
module_init(ISP_camsv_Init);
module_exit(ISP_camsv_Exit);
MODULE_DESCRIPTION("Camera ISP CAMSV driver");
MODULE_AUTHOR("SW2");
MODULE_LICENSE("GPL");
