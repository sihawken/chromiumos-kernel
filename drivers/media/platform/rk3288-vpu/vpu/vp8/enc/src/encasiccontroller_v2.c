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
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Include headers
-----------------------------------------------------------------------------*/
#define LOG_TAG "enc_control"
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
    local function prototypes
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
-        num_ref_buffs amount of reference luma frame buffers to be allocated
-
-    output:
-        asic        base addresses point to allocated memory areas
-
-    return:
-        ENCHW_OK        success.
-        ENCHW_NOK       error: memory allocation failed, no memories allocated
-                        and EWL instance released
-
-----------------------------------------------------------------------------*/
s32 _vp8__enc_asic_mem_alloc_v2(struct asic_data_s *asic, u32 width, u32 height,
			       u32 encoding_type, u32 num_ref_buffs_lum,
			       u32 num_ref_buffs_chr)
{
	u32 mb_total, i;
	struct reg_values_s *regs;
	struct vpumem_linear *buff = NULL;
	s32 ret;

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

	/* _allocate H.264 internal memories */
	if (regs->coding_type != ASIC_JPEG) {
		/* _the sizes of the memories */
		u32 internal_image_luma_size = mb_total * (16 * 16);
		u32 internal_image_chroma_size = mb_total * (2 * 8 * 8);

		ASSERT((num_ref_buffs_lum >= 1) && (num_ref_buffs_lum <= 3));
		ASSERT((num_ref_buffs_chr >= 2) && (num_ref_buffs_chr <= 4));

		for (i = 0; i < num_ref_buffs_lum; i++) {
			ret = vpu_malloc_linear(&asic->internal_image_luma[i],
						internal_image_luma_size);
			if (ret != EWL_OK) {
				_vp8__enc_asic_mem_free_v2(asic);
				return ENCHW_NOK;
			}
		}

		for (i = 0; i < num_ref_buffs_chr; i++) {
			ret =
			    vpu_malloc_linear(&asic->internal_image_chroma[i],
					      internal_image_chroma_size);
			if (ret != EWL_OK) {
				_vp8__enc_asic_mem_free_v2(asic);
				return ENCHW_NOK;
			}
		}

		/* _set base addresses to the registers */
		regs->internal_image_lum_base_w =
		    asic->internal_image_luma[0].phy_addr;
		regs->internal_image_chr_base_w =
		    asic->internal_image_chroma[0].phy_addr;
		if (num_ref_buffs_lum > 1)
			regs->internal_image_lum_base_r[0] =
			    asic->internal_image_luma[1].phy_addr;
		else
			regs->internal_image_lum_base_r[0] =
			    asic->internal_image_luma[0].phy_addr;
		regs->internal_image_chr_base_r[0] =
		    asic->internal_image_chroma[1].phy_addr;

		/* NAL size table, table size must be 64-bit multiple,
		 * space for SEI, MVC prefix, filler and zero at the end of
		 * table. at least 1 macroblock row in every slice.
		 * also used for VP8 partitions. */
		buff = &asic->size_tbl;
		asic->size_tbl_size = (sizeof(u32) * (height + 4) + 7) & (~7);

		ret = vpu_malloc_linear(buff, asic->size_tbl_size);
		if (ret != EWL_OK) {
			_vp8__enc_asic_mem_free_v2(asic);
			return ENCHW_NOK;
		}

		/* H264: CABAC context tables: all qps, intra+inter,
		 * 464 bytes/table.
		 * VP8: the same table is used for probability tables,
		 * 1208 bytes. */
		if (regs->coding_type == ASIC_VP8)
			i = 8 * 55 + 8 * 96;
		else
			i = 52 * 2 * 464;

		ret = vpu_malloc_linear(&asic->cabac_ctx, i);
		if (ret != EWL_OK) {
			_vp8__enc_asic_mem_free_v2(asic);
			return ENCHW_NOK;
		}
		regs->cabac_ctx_base = asic->cabac_ctx.phy_addr;

		/* MV output table: 4 bytes per MB  */

		ret = vpu_malloc_linear(&asic->mv_output, mb_total * 4);
		if (ret != EWL_OK) {
			_vp8__enc_asic_mem_free_v2(asic);
			return ENCHW_NOK;
		}
		regs->mv_output_base = asic->mv_output.phy_addr;

		/* _clear mv output memory */
		for (i = 0; i < mb_total; i++)
			asic->mv_output.vir_addr[i] = 0;

		if (regs->coding_type == ASIC_VP8) {
			/* VP8: table of counter for probability updates. */
			ret = vpu_malloc_linear(&asic->prob_count,
						ASIC_VP8_PROB_COUNT_SIZE);
			if (ret != EWL_OK) {
				_vp8__enc_asic_mem_free_v2(asic);
				return ENCHW_NOK;
			}
			regs->prob_count_base = asic->prob_count.phy_addr;

			/* VP8: segmentation map, 4 bits/mb, 64-bit multiple.*/

			ret = vpu_malloc_linear(&asic->segment_map,
						(mb_total * 4 + 63) / 64 * 8);
			if (ret != EWL_OK) {
				_vp8__enc_asic_mem_free_v2(asic);
				return ENCHW_NOK;
			}
			regs->segment_map_base = asic->segment_map.phy_addr;

			memset(asic->segment_map.vir_addr, 0,
			       asic->segment_map.size);
		}
	}

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------

    _enc_asic_mem_free_V2

    _free HW/SW shared memory

-----------------------------------------------------------------------------*/
void _vp8__enc_asic_mem_free_v2(struct asic_data_s *asic)
{
	ASSERT(asic != NULL);

	if (asic->internal_image_luma[0].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_luma[0]);

	if (asic->internal_image_luma[1].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_luma[1]);

	if (asic->internal_image_chroma[0].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_chroma[0]);

	if (asic->internal_image_chroma[1].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_chroma[1]);

	if (asic->internal_image_chroma[2].vir_addr != NULL)
		vpu_free_linear(&asic->internal_image_chroma[2]);

	if (asic->size_tbl.vir_addr != NULL)
		vpu_free_linear(&asic->size_tbl);

	if (asic->cabac_ctx.vir_addr != NULL)
		vpu_free_linear(&asic->cabac_ctx);

	if (asic->mv_output.vir_addr != NULL)
		vpu_free_linear(&asic->mv_output);

	if (asic->prob_count.vir_addr != NULL)
		vpu_free_linear(&asic->prob_count);

	asic->internal_image_luma[0].vir_addr = NULL;
	asic->internal_image_luma[1].vir_addr = NULL;
	asic->internal_image_chroma[0].vir_addr = NULL;
	asic->internal_image_chroma[1].vir_addr = NULL;
	asic->internal_image_chroma[2].vir_addr = NULL;
	asic->size_tbl.vir_addr = NULL;
	asic->cabac_ctx.vir_addr = NULL;
	asic->mv_output.vir_addr = NULL;
	asic->prob_count.vir_addr = NULL;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
s32 _vp8__enc_asic_check_status_v2(struct asic_data_s *asic)
{
	s32 ret;
	u32 status;

	status = _vp8__enc_asic_get_status(&asic->regs);

	if (status & ASIC_STATUS_ERROR) {
		/* _get registers for debugging */
		VP8__enc_asic_get_registers(asic->ewl, &asic->regs);

		ret = ASIC_STATUS_ERROR;

		/*EWL_release_hw(asic->ewl);*/
	} else if (status & ASIC_STATUS_HW_TIMEOUT) {
		/* _get registers for debugging */
		VP8__enc_asic_get_registers(asic->ewl, &asic->regs);

		ret = ASIC_STATUS_HW_TIMEOUT;

		/*EWL_release_hw(asic->ewl);*/
	} else if (status & ASIC_STATUS_FRAME_READY) {
		VP8__enc_asic_get_registers(asic->ewl, &asic->regs);

		ret = ASIC_STATUS_FRAME_READY;

		/*EWL_release_hw(asic->ewl);*/
	} else if (status & ASIC_STATUS_BUFF_FULL) {
		ret = ASIC_STATUS_BUFF_FULL;
		/* ASIC doesn't support recovery from buffer full situation,
		 * at the same time with buff full ASIC also resets itself. */
		/*EWL_release_hw(asic->ewl);*/
	} else if (status & ASIC_STATUS_HW_RESET) {
		ret = ASIC_STATUS_HW_RESET;

		/*EWL_release_hw(asic->ewl);*/
	} else {
		/* don't check SLICE_READY status bit, it is
		   reseted by IRQ handler */
		/* IRQ received but none of the status bits is high,
		 * so it must be slice ready. */
		ret = ASIC_STATUS_SLICE_READY;
	}

	return ret;
}
