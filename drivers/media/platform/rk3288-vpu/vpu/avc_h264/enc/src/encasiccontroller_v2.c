/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Description : ASIC low level controller
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Include headers
-----------------------------------------------------------------------------*/
#include "../include/encpreprocess.h"
#include "../include/encasiccontroller.h"
#include "../include/enccommon.h"
#include "../include/ewl.h"

/*----------------------------------------------------------------------------
    External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Module defines
-----------------------------------------------------------------------------*/

/* Mask fields */
#define mask_2b		((u32)0x00000003)
#define mask_3b		((u32)0x00000007)
#define mask_4b		((u32)0x0000000F)
#define mask_5b		((u32)0x0000001F)
#define mask_6b		((u32)0x0000003F)
#define mask_11b	((u32)0x000007FF)
#define mask_14b	((u32)0x00003FFF)
#define mask_16b	((u32)0x0000FFFF)

#define HSWREG(n)	((n)*4)

/*----------------------------------------------------------------------------
    Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    _enc_asic_mem_alloc_V2
-
-    allocate HW/SW shared memory
-
-    input:
-        asic        asic_data structure
-        width       width of encoded image, multiple of four
-        height      height of encoded image
-        type        ASIC_MPEG4 / ASIC_H263 / ASIC_JPEG
-
-    output:
-        asic        base addresses point to allocated memory areas
-
-    return:
-        ENCHW_OK        _success.
-        ENCHW_NOK       _error: memory allocation failed, no memories allocated
-                        and EWL instance released
-
-----------------------------------------------------------------------------*/
s32 _enc_asic_mem_alloc_V2(struct asic_data_s *asic, u32 width, u32 height,
			   u32 encoding_type)
{
	u32 mb_total;
	struct reg_values_s *regs;
	struct vpumem_linear *buff = NULL;

	ASSERT(asic != NULL);
	ASSERT(width != 0);
	ASSERT(height != 0);
	ASSERT((height % 2) == 0);
	ASSERT((width % 4) == 0);

	regs = &asic->regs;

	regs->coding_type = encoding_type;

	width = (width + 15) / 16;
	height = (height + 15) / 16;

	mb_total = width * height;

	if (regs->coding_type != ASIC_JPEG) {
		/* _the sizes of the memories */
		u32 internal_image_luma_size = mb_total * (16 * 16);

		u32 internal_image_chroma_size = mb_total * (2 * 8 * 8);

		/* _allocate internal image, not needed for JPEG */
		if (vpu_malloc_linear
		    (&asic->internal_image_luma[0],
		     internal_image_luma_size) != EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}

		if (vpu_malloc_linear
		    (&asic->internal_image_chroma[0],
		     internal_image_chroma_size) != EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}

		/* _allocate internal image, not needed for JPEG */
		if (vpu_malloc_linear
		    (&asic->internal_image_luma[1],
		     internal_image_luma_size) != EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}

		if (vpu_malloc_linear
		    (&asic->internal_image_chroma[1],
		     internal_image_chroma_size) != EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}

		/* _set base addresses to the registers */
		regs->internal_image_lum_base_w =
		    asic->internal_image_luma[0].phy_addr;
		regs->internal_image_chr_base_w =
		    asic->internal_image_chroma[0].phy_addr;
		regs->internal_image_lum_base_r =
		    asic->internal_image_luma[1].phy_addr;
		regs->internal_image_chr_base_r =
		    asic->internal_image_chroma[1].phy_addr;

		/* NAL size table, table size must be 64-bit multiple,
		 * space for zero at the end of table */
		if (regs->coding_type == ASIC_H264) {
			/* _atleast 1 macroblock row in every slice */
			buff = &asic->size_tbl.nal;
			asic->size_tbl_size =
			    (sizeof(u32) * (height + 1) + 7) & (~7);
		}

		if (vpu_malloc_linear(buff, asic->size_tbl_size) != EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}

		/* CABAC context tables: all qps, intra+inter,
		   464 bytes/table  */
		if (vpu_malloc_linear(&asic->cabac_ctx, 52 * 2 * 464) !=
		    EWL_OK) {
			_enc_asic_mem_free_V2(asic);
			return ENCHW_NOK;
		}
		regs->cabac_ctx_base = asic->cabac_ctx.phy_addr;

		if (regs->rice_enable) {
			u32 bytes = ((width + 11) / 12 * (height * 2 - 1)) * 8;
			if (vpu_malloc_linear(&asic->rice_read, bytes) !=
			    EWL_OK) {
				_enc_asic_mem_free_V2(asic);
				return ENCHW_NOK;
			}
			if (vpu_malloc_linear(&asic->rice_write, bytes) !=
			    EWL_OK) {
				_enc_asic_mem_free_V2(asic);
				return ENCHW_NOK;
			}
			regs->rice_read_base = asic->rice_read.phy_addr;
			regs->rice_write_base = asic->rice_write.phy_addr;
		}
	}

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    _enc_asic_mem_free_V2
-
-    free HW/SW shared memory
-
-----------------------------------------------------------------------------*/
void _enc_asic_mem_free_V2(struct asic_data_s *asic)
{
	ASSERT(asic != NULL);

	if (asic->internal_image_luma[0].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_luma[0]);

	if (asic->internal_image_chroma[0].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_chroma[0]);

	if (asic->internal_image_luma[1].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_luma[1]);

	if (asic->internal_image_chroma[1].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_chroma[1]);

	if (asic->size_tbl.nal.vir_addr != NULL)
		vpu_free_linear(&asic->size_tbl.nal);

	if (asic->cabac_ctx.vir_addr != NULL)
		vpu_free_linear(&asic->cabac_ctx);

	if (asic->rice_read.vir_addr != NULL)
		vpu_free_linear(&asic->rice_read);

	if (asic->rice_write.vir_addr != NULL)
		vpu_free_linear(&asic->rice_write);

	asic->internal_image_luma[0].vir_addr = NULL;
	asic->internal_image_chroma[0].vir_addr = NULL;
	asic->internal_image_luma[1].vir_addr = NULL;
	asic->internal_image_chroma[1].vir_addr = NULL;
	asic->size_tbl.nal.vir_addr = NULL;
	asic->cabac_ctx.vir_addr = NULL;
	asic->rice_read.vir_addr = NULL;
	asic->rice_write.vir_addr = NULL;
}

s32 _enc_asic_check_status_V2(struct asic_data_s *asic)
{
	s32 ret;
	u32 status;

	status = _enc_asic_get_status(&asic->regs);

	if (status & ASIC_STATUS_ERROR) {
		ret = ASIC_STATUS_ERROR;
	} else if (status & ASIC_STATUS_HW_RESET) {
		ret = ASIC_STATUS_HW_RESET;
	} else if (status & ASIC_STATUS_FRAME_READY) {
		struct reg_values_s *regs = &asic->regs;

		if (asic->regs.vpuid == 0x30)
			_enc_asic_get_registers_new(asic->ewl, regs);
		else
			_enc_asic_get_registers(asic->ewl, regs);

		ret = ASIC_STATUS_FRAME_READY;
	} else {
		ret = ASIC_STATUS_BUFF_FULL;
		/* we do not support recovery from buffer full situation so */
		/* ASIC has to be stopped                                   */
		_enc_asic_stop(asic->ewl);
	}

	/*EWL_release_hw(asic->ewl);*/
	return ret;
}
