/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __EWL_H__
#define __EWL_H__

#include "../../dec/include/basetype.h"
#include "../../../common/include/vpu_mem.h"
#include "../../../common/include/vpu.h"
/*#include "../../../common/vpu_drv.h"*/

/* Return values */
#define EWL_OK                      0
#define EWL_ERROR                  -1

#define EWL_HW_WAIT_OK              EWL_OK
#define EWL_HW_WAIT_ERROR           EWL_ERROR
#define EWL_HW_WAIT_TIMEOUT         1

/* HW configuration values */
#define EWL_HW_BUS_TYPE_UNKNOWN     0
#define EWL_HW_BUS_TYPE_AHB         1
#define EWL_HW_BUS_TYPE_OCP         2
#define EWL_HW_BUS_TYPE_AXI         3
#define EWL_HW_BUS_TYPE_PCI         4

#define EWL_HW_BUS_WIDTH_UNKNOWN     0
#define EWL_HW_BUS_WIDTH_32BITS      1
#define EWL_HW_BUS_WIDTH_64BITS      2
#define EWL_HW_BUS_WIDTH_128BITS     3

#define EWL_HW_SYNTHESIS_LANGUAGE_UNKNOWN     0
#define EWL_HW_SYNTHESIS_LANGUAGE_VHDL        1
#define EWL_HW_SYNTHESIS_LANGUAGE_VERIALOG     2

#define EWL_HW_CONFIG_NOT_SUPPORTED    0
#define EWL_HW_CONFIG_ENABLED          1

/* Hardware configuration description */
struct _ewl_hw_config_t {
	/* _maximum supported width for video encoding (not JPEG) */
	u32 max_encoded_width;
	/* HW supports H.264 */
	u32 h264_enabled;
	/* HW supports JPEG */
	u32 jpeg_enabled;
	/* HW supports MPEG-4 */
	u32 mpeg4_enabled;
	/* HW supports video stabilization */
	u32 vs_enabled;
	/* HW supports RGB input */
	u32 rgb_enabled;
	/* HW bus type in use */
	u32 bus_type;
	u32 bus_width;
	u32 synthesis_language;
};

/* Allocated linear memory area information */
/*typedef struct EWL_linear_mem {
	u32 *vir_addr;
	u32 phy_addr;
	u32 size;
} VPU_linear_mem_t;*/

/* EWL_init_param is used to pass parameters when initializing the EWL */
struct _ewl_init_param_t {
	u32 client_type;
};

#define EWL_CLIENT_TYPE_H264_ENC         1U
#define EWL_CLIENT_TYPE_MPEG4_ENC        2U
#define EWL_CLIENT_TYPE_JPEG_ENC         3U
#define EWL_CLIENT_TYPE_VIDEOSTAB        4U

/*----------------------------------------------------------------------------
4.  _function prototypes
-----------------------------------------------------------------------------*/

/* _read and return the HW ID register value, static implementation */
u32 _ewl_read_asic_id(void);

/* _read and return HW configuration info, static implementation */
/*EWL_hw_config_t EWL_read_asic_config(void);*/

/* _initialize the EWL instance
 *_returns a wrapper instance or NULL for error
 *EWL_init is called when the encoder instance is initialized */
/*const void *EWL_init(EWL_init_param_t *param);*/

/* _release the EWL instance
 *_returns EWL_OK or EWL_ERROR
 *EWL_release is called when the encoder instance is released */
s32 _ewl_release(const void *inst);

/* _reserve the HW resource for one codec instance
 *EWL_reserve_hw is called when beginning a frame encoding
 *_the function may block until the resource is available.
 *_returns EWL_OK if the resource was successfully reserved for this instance
 *or EWL_ERROR if unable to reserve the resource. */
/*s32 EWL_reserve_hw(const void *inst);*/

/* _release the HW resource
 *EWL_release_hw is called when the HW has finished the frame encoding.
 *_the codec SW will continue the frame encoding but the HW can
 *be used by another codec.*/
/*void EWL_release_hw(const void *inst);*/

/* _frame buffers memory */
/*s32 EWL_malloc_ref_frm(const void *inst, u32 size, VPU_linear_mem_t *info);*/
/*void EWL_free_ref_frm(const void *inst, VPU_linear_mem_t *info);*/

/* SW/HW shared memory */
/*s32 EWL_malloc_linear(const void *inst, u32 size, VPU_linear_mem_t *info);*/
/*void VPU_free_linear(const void *inst, VPU_linear_mem_t *info);*/

/* D-_cache coherence *//* _not in use currently */
/*void EWLD_cache_range_flush(const void *instance, VPU_linear_mem_t *info);*/
/*void EWLD_cache_range_refresh(const void *instance, VPU_linear_mem_t *info);*/

/* _write value to a HW register
 *_all registers are written at once at the beginning of frame encoding
 *_offset is relative to the the HW ID register (#0) in bytes
 *_enable indicates when the HW is enabled. _if shadow registers are used then
 *they must be flushed to the HW registers when enable is '1' before
 *writing the register that enables the HW */
void _ewl_write_reg(const void *inst, u32 offset, u32 val);

/* _read and return the value of a HW register
 *_the status register is read after every macroblock encoding by SW
 *_the other registers which may be updated by the HW are read after
 *BUFFER_FULL or FRAME_READY interrupt
 *_offset is relative to the the HW ID register (#0) in bytes */
u32 _ewl_read_reg(const void *inst, u32 offset);

/* _writing all registers in one call *//*_not in use currently */
void _ewl_write_reg_all(const void *inst, const u32 *table, u32 size);
/* _reading all registers in one call *//*_not in use currently */
void _ewl_read_reg_all(const void *inst, u32 *table, u32 size);

/* HW enable/disable. _this will write <val> to register <offset> and by */
/* this enablig/disabling the hardware */
void _ewl_enable_hw(const void *inst, u32 offset, u32 val);
void _ewl_disable_hw(const void *inst, u32 offset, u32 val);

/* _synchronize SW with HW
 *_returns EWL_HW_WAIT_OK, EWL_HW_WAIT_ERROR or EWL_HW_WAIT_TIMEOUT
 *EWL_wait_hw_rdy is called after enabling the HW to wait for IRQ from HW
 */
s32 _ewl_wait_hw_rdy(const void *inst);

/* SW/SW shared memory handling */
void *_ew_lmalloc(u32 n);
/*void *EW_lcalloc(u32 n, u32 s);*/
/*void EW_lfree(void *p);*/
void *_ew_lmemcpy(void *d, const void *s, u32 n);
void *_ew_lmemset(void *d, s32 c, u32 n);

#endif /*__EWL_H__*/
