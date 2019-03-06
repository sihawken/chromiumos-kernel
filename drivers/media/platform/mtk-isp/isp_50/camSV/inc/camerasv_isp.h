/**
 * Copyright (C) 2015 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef _MT_CAMSV_ISP_H
#define _MT_CAMSV_ISP_H

#ifndef CONFIG_OF
extern void mt_irq_set_sens(unsigned int irq, unsigned int sens);
extern void mt_irq_set_polarity(unsigned int irq, unsigned int polarity);
#endif

/**
 * enforce kernel log enable
 */
#define KERNEL_LOG

/*******************************************************************************
 *
 ********************************************************************************/

#define FIELD unsigned int
#define UINT32 unsigned int
#define ISP_DEV_MAJOR_NUMBER    251
#define ISP_CAMSV_MAGIC         'V'
#define _MAGIC_NUM_ERR_HANDLING_

#define UNI_A_BASE_HW   0x1A003000
#define CAM_A_BASE_HW   0x1A004000
#define CAM_B_BASE_HW   0x1A006000
#define CAM_C_BASE_HW   0x1A008000
#define CAMSV_0_BASE_HW 0x1A050000
#define CAMSV_1_BASE_HW 0x1A051000
#define CAMSV_2_BASE_HW 0x1A052000
#define CAMSV_3_BASE_HW 0x1A053000
#define CAMSV_4_BASE_HW 0x1A054000
#define CAMSV_5_BASE_HW 0x1A055000

#define ISP_REG_RANGE           (PAGE_SIZE*2)
#define MUINT32 unsigned int
#define MINT32 signed int
#define MUINT64 unsigned long long

#define CAM_ISP_PIXEL_BYTE_FP               (3)

#define CAMSV_IMAGE_MAX_WIDTH				4224
#define CAMSV_IMAGE_MAX_LENGTH				3136
#define CAMSV_PAD_SINK			0 /* sinking data */
#define CAMSV_PAD_SOURCE		1 /* sourcing data */
#define CAMSV_PADS			16
#define CAMSV_MAX_MODULES	8
#define CAMSV_MAX_BUFFER	8
#define CAMSV_MAX_LOPS		8
#define CAMSV_PAGE_SIZE		0x400
#define CAMSV_MAX_BUFFERS	32
#define CAMSV_QUEUES		1 /* 1 subdevice, 8x2 video device */
#define CAMSV_NAME			"mtk-camsv"
#define CAMSV_DEVICE_NAME		"MTK CAMSV"
#define CAMSV_ENTITY_NAME		"mtk-camsv-entity"
#ifndef PROPERTY_VALUE_MAX
#define PROPERTY_VALUE_MAX 32
#endif
#define MIN_GRPFRM_TIME_MS          (200)  //subsampled frame time minimum difference
#define MAX_RECENT_GRPFRM_TIME      (2)

/* CamSV pad enumarate */
enum ISP_DEV_PAD_ENUM {
	ISP_CAMSV0_SINK = 0,
	ISP_CAMSV1_SINK,
	ISP_CAMSV2_SINK,
	ISP_CAMSV3_SINK,
	ISP_CAMSV4_SINK,
	ISP_CAMSV5_SINK,
	ISP_CAMSV6_SINK,
	ISP_CAMSV7_SINK,
	ISP_CAMSV0_SOURCE,// 8
	ISP_CAMSV1_SOURCE,
	ISP_CAMSV2_SOURCE,
	ISP_CAMSV3_SOURCE,
	ISP_CAMSV4_SOURCE,
	ISP_CAMSV5_SOURCE,
	ISP_CAMSV6_SOURCE,
	ISP_CAMSV7_SOURCE,
	ISP_DEV_PAD_NUM
};

/* In order with the suquence of device nodes defined in dtsi */
/* in dtsi rule, one hw module should mapping to one node. */
enum ISP_CAMSV_DEV_NODE_ENUM {
	ISP_CAMSYS_CONFIG_IDX = 0,
	ISP_CAMSV0_IDX,
	ISP_CAMSV1_IDX,
	ISP_CAMSV2_IDX,
	ISP_CAMSV3_IDX,
	ISP_CAMSV4_IDX,
	ISP_CAMSV5_IDX,
	ISP_DEV_NODE_NUM
};

/*
 * frame status
 */
enum CAM_FrameST {
	CAM_FST_NORMAL = 0,
	CAM_FST_DROP_FRAME = 1,
	CAM_FST_LAST_WORKING_FRAME = 2,
};

/**
 * interrupt clear type
 */
enum ISP_IRQ_CLEAR_ENUM {
	ISP_IRQ_CLEAR_NONE, /* non-clear wait, clear after wait */
	ISP_IRQ_CLEAR_WAIT, /* clear wait, clear before and after wait */
	ISP_IRQ_CLEAR_STATUS, /* clear specific status only */
	ISP_IRQ_CLEAR_ALL /* clear all status */
};

/**
 * module's interrupt , each module should have its own isr.
 * note:
 * mapping to isr table,ISR_TABLE when using no device tree
 */
enum ISP_CAMSV_IRQ_TYPE_ENUM {
	ISP_IRQ_TYPE_INT_CAMSV_0_ST,
	ISP_IRQ_TYPE_INT_CAMSV_1_ST,
	ISP_IRQ_TYPE_INT_CAMSV_2_ST,
	ISP_IRQ_TYPE_INT_CAMSV_3_ST,
	ISP_IRQ_TYPE_INT_CAMSV_4_ST,
	ISP_IRQ_TYPE_INT_CAMSV_5_ST,
	ISP_IRQ_TYPE_AMOUNT
};

enum ISP_ST_ENUM {
	SIGNAL_INT = 0,
	DMA_INT,
	ISP_IRQ_ST_AMOUNT
};

struct isp_device {
	void __iomem *regs;
	struct device *dev;
	int irq;
};

/* IRQ time information */
struct ISP_IRQ_TIME_STRUCT {
	unsigned int tLastSig_sec; /* time stamp of the latest occurring signal*/
	/* time stamp of the latest occurring signal*/
	unsigned int tLastSig_usec;
	/* time period from marking a signal to user try to wait and get the signal*/
	unsigned int tMark2WaitSig_sec;
	/* time period from marking a signal to user try to wait and get the signal*/
	unsigned int tMark2WaitSig_usec;
	/* time period from latest signal to user try to wait and get the signal*/
	unsigned int tLastSig2GetSig_sec;
	/* time period from latest signal to user try to wait and get the signal*/
	unsigned int tLastSig2GetSig_usec;
	int passedbySigcnt; /* the count for the signal passed by  */
};

/* IRQ event information */
struct ISP_WAIT_IRQ_ST {
	enum ISP_IRQ_CLEAR_ENUM Clear;
	enum ISP_ST_ENUM St_type;
	unsigned int Status; /*ref. enum:ENUM_CAM_INT / ENUM_CAM_DMA_INT ...etc in isp_drv_stddef.h*/
	int UserKey; /* user key for doing interrupt operation */
	unsigned int Timeout;
	struct ISP_IRQ_TIME_STRUCT TimeInfo;
};

/* IRQ structure */
struct ISP_WAIT_IRQ_STRUCT {
	enum ISP_CAMSV_IRQ_TYPE_ENUM Type;
	unsigned int bDumpReg;
	struct ISP_WAIT_IRQ_ST EventInfo;
};

struct ISP_REGISTER_USERKEY_STRUCT {
	int userKey;
	char userName[32]; /* this size must the same as the icamiopipe api - registerIrq(...) */
};

struct ISP_CLEAR_IRQ_ST {
	int UserKey; /* user key for doing interrupt operation */
	enum ISP_ST_ENUM St_type;
	unsigned int Status;
};

struct ISP_CLEAR_IRQ_STRUCT {
	enum ISP_CAMSV_IRQ_TYPE_ENUM Type;
	struct ISP_CLEAR_IRQ_ST EventInfo;
};

/* clear IRQ event information */
struct ISP_REG_STRUCT {
	unsigned int module; /*plz refer to ISP_CAMSV_DEV_NODE_ENUM */
	unsigned int Addr; /* register's addr */
	unsigned int Val; /* register's value */
};

/* clear IRQ structure */
struct ISP_REG_IO_STRUCT {
	struct ISP_REG_STRUCT *pData; /* pointer to ISP_REG_STRUCT */
	unsigned int Count; /* count */
};

#ifdef CONFIG_COMPAT
struct compat_ISP_REG_IO_STRUCT {
	compat_uptr_t pData;
	unsigned int Count; /* count */
};
#endif
/*******************************************************************************
 *
 ********************************************************************************/
struct ISP_USER_INFO_STRUCT {
	pid_t   Pid;
	pid_t   Tid;
};

struct ISP_DUMP_BUFFER_STRUCT {
	unsigned int DumpCmd;
	unsigned int *pBuffer;
	unsigned int BytesofBufferSize;
};

enum ISP_MEMORY_INFO_CMD {
	ISP_MEMORY_INFO_TPIPE_CMD = 1,
	ISP_MEMORY_INFO_CMDQ_CMD
};

struct ISP_GET_DUMP_INFO_STRUCT {
	unsigned int extracmd;
	unsigned int imgi_baseaddr;
	unsigned int tdri_baseaddr;
	unsigned int dmgi_baseaddr;
};
#ifdef CONFIG_COMPAT
struct compat_ISP_DUMP_BUFFER_STRUCT {
	unsigned int DumpCmd;
	compat_uptr_t pBuffer;
	unsigned int BytesofBufferSize;
};

#endif

/* length of the two memory areas */
#define P1_DEQUE_CNT    1
#define RT_BUF_TBL_NPAGES 16
#define ISP_RT_BUF_SIZE 16
#define ISP_RT_CQ0C_BUF_SIZE (ISP_RT_BUF_SIZE)/* (ISP_RT_BUF_SIZE>>1) */
/* pass1 setting sync index */
#define ISP_REG_P1_CFG_IDX 0x4090
/* how many clk levels */
#define ISP_CLK_LEVEL_CNT 10

enum _isp_tg_enum_ {
	_cam_tg_ = 0,
	_cam_tg2_,
	_camsv_tg_,
	_camsv2_tg_,
	_cam_tg_max_
};

enum _isp_dma_enum_ {
	_camsv_imgo_ = 0,
	_camsv_max_,
};


struct ISP_LARB_MMU_STRUCT {
	unsigned int LarbNum;
	unsigned int regOffset;
	unsigned int regVal;
};

struct ISP_RT_IMAGE_INFO_STRUCT {
	unsigned int w; /* tg size */
	unsigned int h;
	unsigned int xsize; /* dmao xsize */
	unsigned int stride;
	unsigned int fmt;
	unsigned int pxl_id;
	unsigned int wbn;
	unsigned int ob;
	unsigned int lsc;
	unsigned int rpg;
	unsigned int m_num_0;
	unsigned int frm_cnt;
	unsigned int bus_size;
};

struct ISP_RT_RRZ_INFO_STRUCT {
	unsigned int srcX; /* crop window start point */
	unsigned int srcY;
	unsigned int srcW; /* crop window size */
	unsigned int srcH;
	unsigned int dstW; /* rrz out size */
	unsigned int dstH;
};

struct ISP_RT_DMAO_CROPPING_STRUCT {
	unsigned int x; /* in pix */
	unsigned int y; /* in pix */
	unsigned int w; /* in byte */
	unsigned int h; /* in byte */
};

struct ISP_RT_BUF_INFO_STRUCT {
	unsigned int memID;
	unsigned int size;
	long long base_vAddr;
	unsigned int base_pAddr;
	unsigned int timeStampS;
	unsigned int timeStampUs;
	unsigned int bFilled;
	unsigned int bProcessRaw;
	struct ISP_RT_IMAGE_INFO_STRUCT image;
	struct ISP_RT_RRZ_INFO_STRUCT rrzInfo;
	struct ISP_RT_DMAO_CROPPING_STRUCT dmaoCrop; /* imgo */
	unsigned int bDequeued;
	signed int bufIdx; /* used for replace buffer */
};

struct ISP_DEQUE_BUF_INFO_STRUCT {
	unsigned int count;
	unsigned int sof_cnt; /* cnt for current sof */
	unsigned int img_cnt; /* cnt for mapping to which sof */
	/* support only deque 1 image at a time */
	/* ISP_RT_BUF_INFO_STRUCT  data[ISP_RT_BUF_SIZE]; */
	struct ISP_RT_BUF_INFO_STRUCT data[P1_DEQUE_CNT];
};

struct ISP_RT_RING_BUF_INFO_STRUCT {
	unsigned int start; /* current DMA accessing buffer */
	unsigned int total_count; /* total buffer number.Include Filled and empty */
	unsigned int empty_count; /* total empty buffer number include current DMA accessing buffer */
	/* previous total empty buffer number include current DMA accessing buffer */
	unsigned int pre_empty_count;
	unsigned int active;
	unsigned int read_idx;
	unsigned int img_cnt; /* cnt for mapping to which sof */
	struct ISP_RT_BUF_INFO_STRUCT data[ISP_RT_BUF_SIZE];
};

enum ISP_RT_BUF_CTRL_ENUM {
	ISP_RT_BUF_CTRL_DMA_EN, ISP_RT_BUF_CTRL_CLEAR, ISP_RT_BUF_CTRL_MAX
};

enum ISP_RTBC_STATE_ENUM {
	ISP_RTBC_STATE_INIT,
	ISP_RTBC_STATE_SOF,
	ISP_RTBC_STATE_DONE,
	ISP_RTBC_STATE_MAX
};

enum ISP_RTBC_BUF_STATE_ENUM {
	ISP_RTBC_BUF_EMPTY,
	ISP_RTBC_BUF_FILLED,
	ISP_RTBC_BUF_LOCKED,
};

enum ISP_RAW_TYPE_ENUM {
	ISP_RROCESSED_RAW,
	ISP_PURE_RAW,
};

struct ISP_RT_BUF_STRUCT {
	enum ISP_RTBC_STATE_ENUM state;
	unsigned long dropCnt;
	struct ISP_RT_RING_BUF_INFO_STRUCT ring_buf[_camsv_max_];
};

struct ISP_BUFFER_CTRL_STRUCT {
	enum ISP_RT_BUF_CTRL_ENUM ctrl;
	enum ISP_CAMSV_IRQ_TYPE_ENUM module;
	enum _isp_dma_enum_ buf_id;
	struct ISP_RT_BUF_INFO_STRUCT *data_ptr;
	struct ISP_RT_BUF_INFO_STRUCT *ex_data_ptr; /* exchanged buffer */
	unsigned char *pExtend;
};

/* reference count */
#define _use_kernel_ref_cnt_

enum ISP_REF_CNT_CTRL_ENUM {
	ISP_REF_CNT_GET,
	ISP_REF_CNT_INC,
	ISP_REF_CNT_DEC,
	ISP_REF_CNT_DEC_AND_RESET_P1_P2_IF_LAST_ONE,
	ISP_REF_CNT_DEC_AND_RESET_P1_IF_LAST_ONE,
	ISP_REF_CNT_DEC_AND_RESET_P2_IF_LAST_ONE,
	ISP_REF_CNT_MAX
};

enum ISP_REF_CNT_ID_ENUM {
	ISP_REF_CNT_ID_IMEM,
	ISP_REF_CNT_ID_ISP_FUNC,
	ISP_REF_CNT_ID_GLOBAL_PIPE,
	ISP_REF_CNT_ID_P1_PIPE,
	ISP_REF_CNT_ID_P2_PIPE,
	ISP_REF_CNT_ID_MAX,
};

struct ISP_REF_CNT_CTRL_STRUCT {
	enum ISP_REF_CNT_CTRL_ENUM ctrl;
	enum ISP_REF_CNT_ID_ENUM id;
	signed int *data_ptr;
};

struct ISP_CLK_INFO {
	unsigned char clklevelcnt; /* how many clk levels */
	unsigned int clklevel[ISP_CLK_LEVEL_CNT]; /* Reocrd each clk level */
};

struct ISP_GET_CLK_INFO {
	unsigned int curClk;
	unsigned int targetClk;
};

struct ISP_PM_QOS_STRUCT {
	unsigned int       fps;
	unsigned int       bw_sum;
};

struct ISP_PM_QOS_INFO_STRUCT {
	unsigned int       bw_value;
	unsigned int       module;
	unsigned int       fps;
};

struct ISP_MULTI_RAW_CONFIG {
	unsigned char HWmodule;
	unsigned char master_module;
	unsigned char slave_cam_num;
	unsigned char twin_module;
	uintptr_t        cq_base_pAddr;
};

struct ISP_RAW_INT_STATUS {
	unsigned int ispIntErr;
	unsigned int ispInt3Err;
};

enum E_CamPixelMode {
	ePixMode_NONE = 0,
	ePixMode_1,
	ePixMode_2,
	ePixMode_4,
	ePixMode_MAX,
	_UNKNOWN_PIX_MODE = ePixMode_NONE,
	_1_PIX_MODE = ePixMode_1,
	_2_PIX_MODE = ePixMode_2,
	_4_PIX_MODE = ePixMode_4,
	_MAX_PIX_MODE = ePixMode_MAX,
};

/**
 *    SV TG data format
 */
enum E_CAMSV_TG_FMT {
	SV_TG_FMT_RAW8      = 0,
	SV_TG_FMT_RAW10     = 1,
	SV_TG_FMT_RAW12     = 2,
	SV_TG_FMT_YUV422    = 3,
	SV_TG_FMT_RAW14     = 4,
	SV_TG_FMT_JPG       = 7,
};

enum E_STATE {
	E_NORMAL,
	E_SUSPEND,
	E_RESUME,
};

enum E_BC_STATUS {
	eCmd_Fail = 0,			//fail
	eCmd_Pass = 1,			//ok
	eCmd_Stop_Pass,			//this state is for stopped already
	eCmd_Suspending_Pass,	//this state is for starting suspending
};

struct C_FSM {
	enum E_STATE	m_State;
	//mutable Mutex			m_lock;
};

struct IspSize {
	unsigned long w;
	unsigned long h;
	unsigned long stride;
	unsigned long xsize;    //unit:byte
};

struct IspPoint {
	long    x;
	long    y;
};

struct IspRect {
	unsigned int    x;
	unsigned int    y;
	unsigned int    floatX; /* x float precise - 32 bit */
	unsigned int    floatY; /* y float precise - 32 bit */
	unsigned long   w;
	unsigned long   h;
};

struct IspMemBuffer {
	unsigned int size;
	unsigned int base_vAddr;//ptr
	unsigned int base_pAddr;//ptr
	unsigned int ofst_addr;
	unsigned int alignment;
};

struct IspOffset {
	unsigned int x;
	unsigned int y;
};

union {
	struct {
		MUINT32 bin_off          :  1;       // 1: force to off frontal binning
		MUINT32 DATA_PATTERN     :  3;       //plz reference to E_CamPattern
		MUINT32 SUBSAMPLE        :  5;       //subsample function,no subsample is subsample = 0.
		MUINT32 PBN_SEP_MODE     :  1;       //plz reference to E_CAMIO_SepMode
		MUINT32 Density          :  2;       // for Dual PD, 0 for Low,1 for High
		MUINT32 SensorNum        :  2;       // plz reference to E_CAMIO_SEN
		MUINT32 DynamicTwin      :  1;       // ON/OFF dynamic twin flow.
		MUINT32 IQlv             :  1;       //plz reference to E_CamIQLevel
		MUINT32 RMB_SEL          :  2;       //plz reference to E_CamRMBSel
		MUINT32 rsv              : 14;
	} Bits;
	MUINT32 Raw;
} CAMIO_Func;

union CAMSV_REG_MODULE_EN_U {
	struct /* 0x1A050510 */{
		FIELD  TG_EN                                 :  1;      /*  0.. 0, 0x00000001 */
		FIELD  rsv_1                                 :  1;      /*  1.. 1, 0x00000002 */
		FIELD  PAK_EN                                :  1;      /*  2.. 2, 0x00000004 */
		FIELD  PAK_SEL                               :  1;      /*  3.. 3, 0x00000008 */
		FIELD  IMGO_EN                               :  1;      /*  4.. 4, 0x00000010 */
		FIELD  DOWN_SAMPLE_EN                        :  1;      /*  5.. 5, 0x00000020 */
		FIELD  rsv_6                                 :  2;      /*  6.. 7, 0x000000C0 */
		FIELD  DOWN_SAMPLE_PERIOD                    :  6;      /*  8..13, 0x00003F00 */
		FIELD  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		FIELD  SW_PASS1_DONE_FRAME_CNT               :  6;      /* 16..21, 0x003F0000 */
		FIELD  rsv_22                                :  8;      /* 22..29, 0x3FC00000 */
		FIELD  DB_EN                                 :  1;      /* 30..30, 0x40000000 */
		FIELD  DB_LOCK                               :  1;      /* 31..31, 0x80000000 */
	} Bits;
	UINT32 Raw;
};   /* CAMSV_MODULE_EN, CAMSV_0_MODULE_EN*/

union CAMSV_REG_FMT_SEL_U {
	struct /* 0x1A050514 */{
		FIELD  TG1_FMT                               :  3;      /*  0.. 2, 0x00000007 */
		FIELD  rsv_3                                 :  1;      /*  3.. 3, 0x00000008 */
		FIELD  TG1_SW                                :  2;      /*  4.. 5, 0x00000030 */
		FIELD  rsv_6                                 :  2;      /*  6.. 7, 0x000000C0 */
		FIELD  LP_MODE                               :  1;      /*  8.. 8, 0x00000100 */
		FIELD  HLR_MODE                              :  1;      /*  9.. 9, 0x00000200 */
		FIELD  rsv_10                                : 22;      /* 10..31, 0xFFFFFC00 */
	} Bits;
	UINT32 Raw;
}; /* CAMSV_FMT_SEL, CAMSV_0_FMT_SEL*/

union CAMSV_REG_INT_STATUS_U {
	struct /* 0x1A05051C */ {
		FIELD  VS1_ST                                :  1;      /*  0.. 0, 0x00000001 */
		FIELD  TG_ST1                                :  1;      /*  1.. 1, 0x00000002 */
		FIELD  TG_ST2                                :  1;      /*  2.. 2, 0x00000004 */
		FIELD  EXPDON1_ST                            :  1;      /*  3.. 3, 0x00000008 */
		FIELD  TG_ERR_ST                             :  1;      /*  4.. 4, 0x00000010 */
		FIELD  TG_GBERR_ST_T                           :  1;      /*  5.. 5, 0x00000020 */
		FIELD  TG_DROP_INT_ST                        :  1;      /*  6.. 6, 0x00000040 */
		FIELD  TG_SOF1_INT_ST                        :  1;      /*  7.. 7, 0x00000080 */
		FIELD  rsv_8                                 :  2;      /*  8.. 9, 0x00000300 */
		FIELD  PASS1_DON_ST                          :  1;      /* 10..10, 0x00000400 */
		FIELD  rsv_11                                :  5;      /* 11..15, 0x0000F800 */
		FIELD  IMGO_ERR_ST                           :  1;      /* 16..16, 0x00010000 */
		FIELD  IMGO_OVERR_ST                         :  1;      /* 17..17, 0x00020000 */
		FIELD  rsv_18                                :  1;      /* 18..18, 0x00040000 */
		FIELD  IMGO_DROP_ST                          :  1;      /* 19..19, 0x00080000 */
		FIELD  SW_PASS1_DON_ST                       :  1;      /* 20..20, 0x00100000 */
		FIELD  TG_SOF_WAIT_ST                        :  1;      /* 21..21, 0x00200000 */
		FIELD  rsv_22                                : 10;      /* 22..31, 0xFFC00000 */
	} Bits;
	UINT32 Raw;
};  /* , CAMSV_0_INT_STATUS*/

union CAMSV_REG_TG_SEN_GRAB_PXL {
	struct /* 0x1A050238 */
	{
		FIELD  PXL_S                                 : 15;      /*  0..14, 0x00007FFF */
		FIELD  rsv_15                                :  1;      /* 15..15, 0x00008000 */
		FIELD  PXL_E                                 : 15;      /* 16..30, 0x7FFF0000 */
		FIELD  rsv_31                                :  1;      /* 31..31, 0x80000000 */
	} Bits;
	UINT32 Raw;
}; /* CAMSV_TG_SEN_GRAB_PXL, CAMSV_0_TG_SEN_GRAB_PXL*/

union CAMSV_REG_TG_SEN_GRAB_LIN {
	struct /* 0x1A05023C */
	{
		FIELD  LIN_S                                 : 14;      /*  0..13, 0x00003FFF */
		FIELD  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		FIELD  LIN_E                                 : 14;      /* 16..29, 0x3FFF0000 */
		FIELD  rsv_30                                :  2;      /* 30..31, 0xC0000000 */
	} Bits;
	UINT32 Raw;
}; /* CAMSV_TG_SEN_GRAB_LIN, CAMSV_0_TG_SEN_GRAB_LIN*/


union CAMSV_REG_TG_FRM_CNT_ST {
	struct /* 0x1A050264 */
	{
		FIELD  REZ_OVRUN_FCNT                        :  4;      /*  0.. 3, 0x0000000F */
		FIELD  rsv_4                                 :  4;      /*  4.. 7, 0x000000F0 */
		FIELD  GRAB_ERR_FCNT                         :  4;      /*  8..11, 0x00000F00 */
		FIELD  rsv_12                                : 20;      /* 12..31, 0xFFFFF000 */
	} Bits;
	UINT32 Raw;
};   /* CAMSV_TG_FRM_CNT_ST, CAMSV_0_TG_FRM_CNT_ST*/

union CAMSV_REG_TG_FRMSIZE_ST {
	struct /* 0x1A050268 */
	{
		FIELD  LINE_CNT                              : 14;      /*  0..13, 0x00003FFF */
		FIELD  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		FIELD  PXL_CNT                               : 15;      /* 16..30, 0x7FFF0000 */
		FIELD  rsv_31                                :  1;      /* 31..31, 0x80000000 */
	} Bits;
	UINT32 Raw;
};   /* CAMSV_TG_FRMSIZE_ST, CAMSV_0_TG_FRMSIZE_ST*/

union CAMSV_REG_TG_INTER_ST {
	struct /* 0x1A05026C */
	{
		FIELD  SYN_VF_DATA_EN                        :  1;      /*  0.. 0, 0x00000001 */
		FIELD  OUT_RDY                               :  1;      /*  1.. 1, 0x00000002 */
		FIELD  OUT_REQ                               :  1;      /*  2.. 2, 0x00000004 */
		FIELD  rsv_3                                 :  5;      /*  3.. 7, 0x000000F8 */
		FIELD  TG_CAM_CS                             :  6;      /*  8..13, 0x00003F00 */
		FIELD  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		FIELD  CAM_FRM_CNT                           :  8;      /* 16..23, 0x00FF0000 */
		FIELD  rsv_24                                :  8;      /* 24..31, 0xFF000000 */
	} Bits;
	UINT32 Raw;
}; /* CAMSV_TG_INTER_ST, CAMSV_0_TG_INTER_ST*/

union CAMSV_REG_TG_FRMSIZE_ST_R {
	struct /* 0x1A0502AC */
	{
		FIELD  LINE_CNT                              : 14;      /*  0..13, 0x00003FFF */
		FIELD  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		FIELD  PXL_CNT                               : 15;      /* 16..30, 0x7FFF0000 */
		FIELD  rsv_31                                :  1;      /* 31..31, 0x80000000 */
	} Bits;
	UINT32 Raw;
}; /* CAMSV_TG_FRMSIZE_ST_R, CAMSV_0_TG_FRMSIZE_ST_R*/

enum EImageRotation {
	eImgRot_0      = 0, //
	eImgRot_90,         //90 CW
	eImgRot_180,
	eImgRot_270
};

/*******************************************************************************
 * Image Rotation.
 ********************************************************************************/
enum EImageFlip {
	eImgFlip_OFF     = 0, //
	eImgFlip_ON      = 1, //
};

/*******************************************************************************
 * raw image pixel ID
 ********************************************************************************/
enum ERawPxlID {
	ERawPxlID_B   = 0,  // B Gb Gr R
	ERawPxlID_Gb,       // Gb B R Gr
	ERawPxlID_Gr,       // Gr R B Gb
	ERawPxlID_R         // R Gr Gb B
};


/*******************************************************************************
 * Muti-Plane Buffer Index
 ********************************************************************************/
enum E_BufPlaneID {
	ePlane_1st = 0,
	ePlane_2nd,
	ePlane_3rd,
	ePlane_max,
};


/*******************************************************************************
 * image resizer
 ********************************************************************************/
struct STImgResize {
	MUINT32 src_x;
	MUINT32 src_y;
	MUINT32 src_w;
	MUINT32 src_h;
	MUINT32 tar_x;
	MUINT32 tar_y;
	MUINT32 tar_w;
	MUINT32 tar_h;
};

/*******************************************************************************
 * image crop
 ********************************************************************************/
struct STImgCrop {
	MUINT32      x;
	MUINT32      y;
	MUINT32      floatX; /* x float precise - 32 bit */
	MUINT32      floatY; /* y float precise - 32 bit */
	MUINT32      w;
	MUINT32      h;
	MUINT32		 img_fmt; //EImageFormat
	MUINT32      enqueue_img_stride;
};

/**
 *    TG data format
 */
enum E_CAM_CTL_TG_FMT {
	TG_FMT_RAW8     = 0,
	TG_FMT_RAW10    = 1,
	TG_FMT_RAW12    = 2,
	TG_FMT_YUV422   = 3,
	TG_FMT_RAW14    = 4,
	TG_FMT_RGB565   = 5,
	TG_FMT_RGB888   = 6,
	TG_FMT_JPG      = 7,
};

/**
 *    IMGO WDMA data format
 */
enum E_CAM_CTL_IMGO_FMT {
	IMGO_FMT_YUV422_1P  = 0,
	IMGO_FMT_RAW8       = 8,
	IMGO_FMT_RAW10      = 9,
	IMGO_FMT_RAW12      = 10,
	IMGO_FMT_RAW14      = 11,
	IMGO_FMT_RAW8_2B    = 12,
	IMGO_FMT_RAW10_2B   = 13,
	IMGO_FMT_RAW12_2B   = 14,
	IMGO_FMT_RAW14_2B   = 15,
	IMGO_FMT_RAW10_MIPI = 16,
};

/**
 *    RRZO WDMA data format
 */

enum E_CAM_CTL_RRZO_FMT {
	RRZO_FMT_RAW8       = 0,
	RRZO_FMT_RAW10      = 1,
	RRZO_FMT_RAW12      = 2,
	RRZO_FMT_RAW14      = 3,
};

/**
 *    TG data swap(YUV,RGB only)
 */

enum E_CAM_CTL_TG_SWAP {
	TG_SW_UYVY = 0,
	TG_SW_YUYV = 1,
	TG_SW_VYUY = 2,
	TG_SW_YVYU = 3,

	TG_SW_RGB  = 0,

	TG_SW_BGR  = 2,
};

/******************************************************************************
 *
 * @enum EImageFormat
 * @brief Image format Enumeration.
 *
 ******************************************************************************/
enum EImageFormat {
/*
 * This format is used to carry task-specific data which does not have a
 * standard image structure. The details of the format are left to the two
 * endpoints.
 *
 * Buffers of this format must have a height of 1, and width equal to their
 * size in bytes.
 */
	eImgFmt_RGBA8888 = 1, /*!< RGBA (32-bit; LSB:R, MSB:A), 1 plane */
	eImgFmt_RGBX8888 = 2, /*!< RGBX (32-bit; LSB:R, MSB:X), 1 plane */
	eImgFmt_RGB888 = 3, /*!< RGB 888 (24-bit), 1 plane (RGB) */
	eImgFmt_RGB565 = 4, /*!< RGB 565 (16-bit), 1 plane */
	eImgFmt_BGRA8888 = 5, /*!< BGRA (32-bit; LSB:B, MSB:A), 1 plane */

	eImgFmt_YUY2 = 0x14,/* !< 422 format, 1 plane (YUYV) */

	eImgFmt_NV16 = 0x10, /* !< 422 format, 2 plane (Y),(UV) */
	eImgFmt_NV21 = 0x11, /* !< 420 format, 2 plane (Y),(VU) */

	eImgFmt_YV12  = 842094169, /*!< 420 format, 3 plane (Y),(V),(U) */

/**************************************************************************
 * 0x2000 - 0x2FFF
 *
 * This range is reserved for pixel formats that are specific to the HAL implementation.
 **************************************************************************/
	eImgFmt_UNKNOWN = 0x0000, /*!< unknown */
	eImgFmt_VENDOR_DEFINED_START = 0x2000, /*!< vendor definition start */

	/* please add YUV format after eImgFmt_YUV_START */
	eImgFmt_YUV_START = eImgFmt_VENDOR_DEFINED_START,
	eImgFmt_YVYU = eImgFmt_YUV_START, /*!< 422 format, 1 plane (YVYU) */
	eImgFmt_UYVY, /*!< 422 format, 1 plane (UYVY) */
	eImgFmt_VYUY, /*!< 422 format, 1 plane (VYUY) */

	eImgFmt_NV61, /*!< 422 format, 2 plane (Y),(VU) */
	eImgFmt_NV12, /*!< 420 format, 2 plane (Y),(UV) */
	eImgFmt_NV12_BLK, /*!< 420 format block mode, 2 plane (Y),(UV) */
	eImgFmt_NV21_BLK, /*!< 420 format block mode, 2 plane (Y),(VU) */

	eImgFmt_YV16, /*!< 422 format, 3 plane (Y),(V),(U) */
	eImgFmt_I420, /*!< 420 format, 3 plane (Y),(U),(V) */
	eImgFmt_I422, /*!< 422 format, 3 plane (Y),(U),(V) */

	/* please add RGB format after eImgFmt_RGB_START */
	eImgFmt_RGB_START = 0x2100,
	eImgFmt_ARGB8888 = eImgFmt_RGB_START, /*!< ARGB (32-bit; LSB:A, MSB:B), 1 plane */
	eImgFmt_ARGB888 = eImgFmt_ARGB8888, /*!< deprecated; Replace it with eImgFmt_ARGB8888 */
	eImgFmt_RGB48, /*!< RGB 48(16x3, 48-bit; LSB:R, MSB:B), 1 plane */

	/* please add RAW format after eImgFmt_RAW_START */
	eImgFmt_RAW_START = 0x2200,
	eImgFmt_BAYER8 = eImgFmt_RAW_START, /*!< Bayer format, 8-bit */
	eImgFmt_BAYER10, /*!< Bayer format, 10-bit */
	eImgFmt_BAYER12, /*!< Bayer format, 12-bit */
	eImgFmt_BAYER14, /*!< Bayer format, 14-bit */

	eImgFmt_FG_BAYER8, /*!< Full-G (8-bit) */
	eImgFmt_FG_BAYER10, /*!< Full-G (10-bit) */
	eImgFmt_FG_BAYER12, /*!< Full-G (12-bit) */
	eImgFmt_FG_BAYER14, /*!< Full-G (14-bit) */
};

/**
 *
 * @brief Camera point type.
 *
 */
struct MPoint {
	int                  x;
	int                  y;
};

/**
 *
 * @brief Camera size type.
 *
 */
struct MSize {
	int                  w;
	int                  h;
};

/*
 *
 * @brief Camera rectangle type.
 *
 */
struct MRect {
	struct MPoint                      p;      //  left-top corner
	struct MSize                       s;      //  width, height
};


/*
 * @enum E_CamIQLevel
 *
 * @Image Quality level for dynamic bin
 *
 */
enum E_CamIQLevel {
	eCamIQ_L = 0,
	eCamIQ_H,
	eCamIQ_MAX,
};

/**
 * buffer extension info
 */
struct BufInfo_Ext {
	bool       bReplace;
	MUINT32     u4BufSize[ePlane_max];
	MUINT32    u4BufVA[ePlane_max];
	MUINT32    u4BufPA[ePlane_max];
	MINT32      memID[ePlane_max];
	MINT32      bufSecu[ePlane_max];
	MINT32      bufCohe[ePlane_max];
};


struct CAMSV_PORT_INFO {
	MUINT32     u4HwModule;     //  CamSV module
	bool        wakelock;
	MUINT32     dfs_ctrl;
	MUINT32     userCount;
	char *userName;
	MUINT32       eImgFmt;        //  Image Pixel Format
	enum EImageRotation       eImgRot;        //  Image Rotation degree in CW
	enum EImageFlip      eImgFlip;       //  Image Flip ON/OFF
	enum ERawPxlID     eRawPxlID;      //  raw data pixel ID
	enum E_CamPixelMode  ePxlMode;       //  seninf/tg sampling mode
	MUINT32 imgo_fmt;
	MINT32 pixel_byte_imgo;

	MUINT32     u4MagicNum;     //  magic number for tuning queue
	MUINT32     u4PureRaw;
	MUINT32     u4PureRawPak;
	MUINT32     u4ImgWidth;     //  Image Width
	MUINT32     u4ImgHeight;    //  Image Height
	MUINT32     u4Offset;       //  Image offset byte size
	//  Image line byte size,0 for one or Y plae/1 for u or uv plane/2 for v plane
	MUINT32     u4Stride[ePlane_max];
	struct STImgCrop   crop1;           // image crop info. (ring buffer use curz to run crop)
	struct STImgResize resize1;
	struct STImgCrop   crop2;           // image crop info. (ring buffer use curz to run crop)
	struct STImgResize resize2;
	struct STImgCrop   crop3;           // image crop info. (ring buffer use curz to run crop)
	struct STImgResize resize3;

	//PortID
	MUINT32     type     :   8;      //  EPortType
	MUINT32     index    :   8;      //  port index
	MUINT32     inout    :   1;      //  0:in/1:out
	MUINT32     capbility:   2;      // dma port capbility
	MUINT32     bOver4lane:   1;      // 0:flase/1:true
	MUINT32     tgFps;              // fps x 10
	MUINT32     tTimeClk;           // 10 -> 1mhz.   20->2mhz

	//BufInfo
	MUINT32     u4BufSize[ePlane_max];  //  Per buffer size
	MUINT32    u4BufVA[ePlane_max];    //  Vir Address of pool
	MUINT32    u4BufPA[ePlane_max];    //  Phy Address of pool
	MUINT32    u4BufOffset[ePlane_max];
	MINT32      memID[ePlane_max];      //  memory ID
	MINT32      bufSecu[ePlane_max];
	MINT32      bufCohe[ePlane_max];
	struct BufInfo_Ext replace;
	struct BufInfo_Ext Frame_Header;
	MUINT64     i4TimeStamp_sec;//  time stamp in seconds.
	MUINT32     i4TimeStamp_us; //  time stamp in microseconds
	MUINT32     img_w;
	MUINT32     img_h;
	MUINT32     img_stride;
	MUINT32     img_fmt;
	MUINT32     img_pxl_id;
	MUINT32     m_num;
	MUINT32     frm_cnt;
	MUINT32     raw_type;   //0:proc, 1:pure, 2 before lsc
	MUINT32     jpg_size;
	MUINT32     xoffset;    //starting x-offset of dma
	MUINT32     yoffset;    //starting y-offset of dma
	struct MRect       crop_win;   //crop windon, IN TG coordinate axis
	struct MSize       DstSize;    // image w/h on dram
	MUINT32 *m_pPrivate; //reserved pointer
	bool       m_highlightData;
	enum E_CamIQLevel  eIQlv;
	bool        bUF_DataFmt;

	//CAMIO_Func
	MUINT32 m_SubSample;
};

struct CAMSV_PORTS_INFO {
	struct CAMSV_PORT_INFO camsv_inport_info[CAMSV_MAX_MODULES];
	struct CAMSV_PORT_INFO camsv_outport_info[CAMSV_MAX_MODULES];
};

struct ST_CAMSV_TOP_CTRL {
	union CAMSV_REG_MODULE_EN_U            FUNC_EN;
	union CAMSV_REG_FMT_SEL_U              FMT_SEL;
};

struct CAMSV_TG_CTRL {
	enum ISP_CAMSV_DEV_NODE_ENUM m_hwModule;
	unsigned int m_continuous;
	unsigned int m_SubSample;
	struct IspRect m_Crop;
	enum E_CamPixelMode m_PixMode;
};

struct CAMSV_TOP_CTRL {
	enum ISP_CAMSV_DEV_NODE_ENUM m_hwModule;
	struct ST_CAMSV_TOP_CTRL     camsv_top_ctl;
	//signal subample . 0: no subsample. Vsync/SOF/P1_DONE use the sample subsample
	unsigned int               SubSample;
	enum E_CamPixelMode        m_PixMode; // Seninf pixel mode
	bool m_bBusy;
	bool bForce;
};

struct IspDMACfg {
	enum ISP_CAMSV_DEV_NODE_ENUM m_hwModule;
	struct IspMemBuffer    memBuf;
	struct IspSize         size;
	struct IspOffset       offset;
	struct IspRect         crop;
	int             pixel_byte;
	int             swap;
	int             format_en;
	int             format;
	int             bus_size_en;
	int             bus_size;
	int             memBuf_c_ofst;
	int             memBuf_v_ofst;
	int             v_flip_en;
	unsigned int         capbility;      //port capbility
	unsigned int         Header_Addr;
	MUINT32         m_fps;
	enum E_CamPixelMode  m_PixMode;
	union CAMSV_REG_FMT_SEL_U fmt_sel;
};

//////////////////////////////////////////////////////////////////////////////
/**
 *    class for timestamp asscess
 */
enum TSTMP_MODE {
	LOCAL_MODE = 0,
	GLOBAL_MODE = 1
};

struct S_START_T {
	MUINT32 sec;
	MUINT32 usec;
};

struct CAMSV_TIMESTAMP {
	enum ISP_CAMSV_DEV_NODE_ENUM m_hwModule;
	enum TSTMP_MODE      m_stmpMode;
	struct S_START_T     m_startTime;            // systemT of 1st SOF
	MUINT32             m_TimeClk;             // 10 -> 1mhz, 20-> 2mhz
};

/**
 *class for CAMSV DAMO ctrl, support only deque/enque 1 image at 1 time.
 */
struct CAMSV_BUF_CTRL {
	enum ISP_CAMSV_DEV_NODE_ENUM m_hwModule;
	MUINT32  m_fps;//fps here is sw operation frequency, m_fps = sensor fps / signal subsample.
	//upadted through normalpipe enque, for dynamic change deque timeout
	MUINT32  m_recentFrmTimeMs[ISP_DEV_NODE_NUM][MAX_RECENT_GRPFRM_TIME];
	struct CAMSV_TIMESTAMP *m_pTimeStamp;
	MUINT32                 m_buf_cnt;
	MUINT32                 m_sub_ratio;

	struct C_FSM                   m_FSM;
#undef MAX_DEPTH
#define MAX_DEPTH   (32)
};

struct camsv_fmt {
	u32 mbus_code;
	u32 fourcc;
};

static const struct camsv_fmt camsv_formats[] = {
	{	/* put default entry at beginning */
		.mbus_code	= MEDIA_BUS_FMT_SBGGR8_1X8,
		.fourcc		= V4L2_PIX_FMT_SBGGR8,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGBRG8_1X8,
		.fourcc		= V4L2_PIX_FMT_SGBRG8,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGRBG8_1X8,
		.fourcc		= V4L2_PIX_FMT_SGRBG8,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SRGGB8_1X8,
		.fourcc		= V4L2_PIX_FMT_SRGGB8,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SBGGR10_1X10,
		.fourcc		= V4L2_PIX_FMT_SBGGR10,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGBRG10_1X10,
		.fourcc		= V4L2_PIX_FMT_SGBRG10,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGRBG10_1X10,
		.fourcc		= V4L2_PIX_FMT_SGRBG10,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SRGGB10_1X10,
		.fourcc		= V4L2_PIX_FMT_SRGGB10,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SBGGR12_1X12,
		.fourcc		= V4L2_PIX_FMT_SBGGR12,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGBRG12_1X12,
		.fourcc		= V4L2_PIX_FMT_SGBRG12,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SGRBG12_1X12,
		.fourcc		= V4L2_PIX_FMT_SGRBG12,
	}, {
		.mbus_code	= MEDIA_BUS_FMT_SRGGB12_1X12,
		.fourcc		= V4L2_PIX_FMT_SRGGB12,
	},
};

#define NUM_FORMATS ARRAY_SIZE(camsv_formats)

struct camsv_vb2_pridata {
	void *vaddr;
	unsigned long size;
	struct device *dev;
};

struct camsv_bus_info {
	u32 port;
	u32 lanes;
};

struct camsv_Module {
	/* mutex to be used by vb2_queue */
	struct mutex lock;
	struct media_pipeline pipe;
	struct camsv_bus_info businfo;
	struct v4l2_subdev *sensor;
	void __iomem *base;

	/* Subdev, CamSV input /dev/v4l-subdevX */
	struct v4l2_subdev subdev;
	struct media_pad subdev_pads[CAMSV_PADS];
	struct v4l2_mbus_framefmt subdev_fmt;
	atomic_t frame_sequence;

	/* Video device, CamSV output /dev/videoX */
	struct v4l2_fh vfh;
	struct v4l2_ctrl_handler hdl;
	struct video_device vdev;
	struct media_pad vdev_pad;
	struct v4l2_pix_format_mplane format;
	struct vb2_queue vbq;

	/* port information */
	struct CAMSV_PORT_INFO camsv_port_input;
	struct CAMSV_PORT_INFO camsv_port_output;
	struct CAMSV_TG_CTRL camsv_TGCtrl;
	struct CAMSV_TOP_CTRL camsv_TopCtrl;
	struct IspDMACfg camsv_DmaImgo;
	struct CAMSV_BUF_CTRL camsv_FbcImgo;
	struct CAMSV_TIMESTAMP camsv_pTime;

	union {
		struct v4l2_pix_format		pix;     /* V4L2_BUF_TYPE_VIDEO_CAPTURE */
		struct v4l2_pix_format_mplane	pix_mp;  /* V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE */
	} fmt;

	/* Buffer queue related */
	dma_addr_t fbpt_bus_addr;
	struct camsv_buffer *bufs[CAMSV_MAX_BUFFERS];
	unsigned int bufs_first;	/* Index of the first used entry */
	unsigned int bufs_next;	/* Index of the first unused entry */
	atomic_t bufs_queued;

	struct list_head	capture;
	struct isp_device ispDevice;
};


struct camsv_device {
	struct device *dev;
	void __iomem *base;
	struct v4l2_device v4l2_dev;
	struct camsv_Module camsv_module[CAMSV_MAX_MODULES];
	struct camsv_Module *cur_module;
	/* mutex to be used by video_device */
	struct mutex lock;
	void *vb2_alloc_ctx;
	bool streaming;
	bool        wakelock;
	MUINT32     dfs_ctrl;
	MUINT32     userCount;

	struct v4l2_async_notifier notifier;
	struct media_device media_dev;

};

struct camsv_buffer {
	struct vb2_v4l2_buffer vbb;
	u32 *lop;
	dma_addr_t lop_bus_addr;
	unsigned int offset;
	struct list_head	queue;
	int				bufnum;
	bool			discard;
};

struct camsv_fh {
	struct v4l2_fh vfh;
	struct video_device *vdec;
	struct vb2_queue *queue;
	struct v4l2_format format;
	struct ISP_USER_INFO_STRUCT pUserInfo;
};

static inline struct camsv_Module *vb2q_to_camsv_module(struct vb2_queue *vq)
{
	return container_of(vq, struct camsv_Module, vbq);
}

static inline struct camsv_Module *videodev_to_camsv_module(struct video_device *vdev)
{
	return container_of(vdev, struct camsv_Module, vdev);
}

static inline struct camsv_Module *subdev_to_camsv_module(struct v4l2_subdev *sdev)
{
	return container_of(sdev, struct camsv_Module, subdev);
}

enum ISP_CAMSV_CMD_ENUM {
	ISP_CAMSV_CMD_INIT = BASE_VIDIOC_PRIVATE + 1,
	ISP_CAMSV_CMD_UNINIT = BASE_VIDIOC_PRIVATE + 2,
	ISP_CAMSV_CMD_WAIT_IRQ = BASE_VIDIOC_PRIVATE + 3,
	ISP_CAMSV_CMD_SUSPEND = BASE_VIDIOC_PRIVATE + 4,
	ISP_CAMSV_CMD_RESUME = BASE_VIDIOC_PRIVATE + 5,
};

#define ISP_CANMSV_INIT _IOWR(ISP_CAMSV_MAGIC, ISP_CAMSV_CMD_INIT, struct CAMSV_PORTS_INFO)
#define ISP_CANMSV_UNINIT _IOWR(ISP_CAMSV_MAGIC, ISP_CAMSV_CMD_UNINIT, struct CAMSV_PORTS_INFO)
#define ISP_CANMSV_WAIT_IRQ _IOWR(ISP_CAMSV_MAGIC, ISP_CAMSV_CMD_WAIT_IRQ, struct ISP_WAIT_IRQ_ST)
#define ISP_CANMSV_SUSPEND _IOWR(ISP_CAMSV_MAGIC, ISP_CAMSV_CMD_SUSPEND, unsigned int)
#define ISP_CANMSV_RESUME _IOWR(ISP_CAMSV_MAGIC, ISP_CAMSV_CMD_RESUME, unsigned int)

#endif

