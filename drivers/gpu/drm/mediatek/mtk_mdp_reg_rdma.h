/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MDP_RDMA_REGS_H__
#define __MDP_RDMA_REGS_H__

#if !defined(REG_FLD)
#define REG_FLD(width, shift) \
	((unsigned int)((((width) & 0xFF) << 16) | ((shift) & 0xFF)))
#endif
#if !defined(REG_FLD_WIDTH)
#define REG_FLD_WIDTH(field) \
	((unsigned int)(((field) >> 16) & 0xFF))
#endif
#if !defined(REG_FLD_SHIFT)
#define REG_FLD_SHIFT(field) \
	((unsigned int)((field) & 0xFF))
#endif
#if !defined(REG_FLD_MASK)
#define REG_FLD_MASK(field) \
((REG_FLD_WIDTH(field) == 32) \
? (0xFFFFFFFF) \
: ((((unsigned int)(1 << REG_FLD_WIDTH(field)) - 1) << REG_FLD_SHIFT(field))))
#endif
#if !defined(REG_FLD_VAL)
#define REG_FLD_VAL(field, val) \
	(((val) << REG_FLD_SHIFT(field)) & REG_FLD_MASK(field))
#endif

#define MDP_RDMA_EN                                            0x000
#define MDP_RDMA_RESET                                         0x008
#define MDP_RDMA_INTERRUPT_ENABLE                              0x010
#define MDP_RDMA_INTERRUPT_STATUS                              0x018
#define MDP_RDMA_CON                                           0x020
#define MDP_RDMA_GMCIF_CON                                     0x028
#define MDP_RDMA_SRC_CON                                       0x030
#define MDP_RDMA_COMP_CON                                      0x038
#define MDP_RDMA_MF_BKGD_SIZE_IN_BYTE                          0x060
#define MDP_RDMA_MF_BKGD_SIZE_IN_PIXEL                         0x068
#define MDP_RDMA_MF_SRC_SIZE                                   0x070
#define MDP_RDMA_MF_CLIP_SIZE                                  0x078
#define MDP_RDMA_MF_OFFSET_1                                   0x080
#define MDP_RDMA_SF_BKGD_SIZE_IN_BYTE                          0x090
#define MDP_RDMA_MF_BKGD_H_SIZE_IN_PIXEL                       0x098
#define MDP_RDMA_TARGET_LINE                                   0x0a0
#define MDP_RDMA_SRC_OFFSET_0                                  0x118
#define MDP_RDMA_SRC_OFFSET_1                                  0x120
#define MDP_RDMA_SRC_OFFSET_2                                  0x128
#define MDP_RDMA_SRC_OFFSET_WP                                 0x148
#define MDP_RDMA_SRC_OFFSET_HP                                 0x150
#define MDP_RDMA_TRANSFORM_0                                   0x200
#define MDP_RDMA_DMA_CON_0                                     0x240
#define MDP_RDMA_UTRA_H_CON_0                                  0x248
#define MDP_RDMA_UTRA_L_CON_0                                  0x250
#define MDP_RDMA_DMABUF_CON_1                                  0x258
#define MDP_RDMA_ULTRA_TH_HIGH_CON_1                           0x260
#define MDP_RDMA_ULTRA_TH_LOW_CON_1                            0x268
#define MDP_RDMA_DMABUF_CON_2                                  0x270
#define MDP_RDMA_UTRA_H_CON_2                                  0x278
#define MDP_RDMA_ULTRA_TH_LOW_CON_2                            0x280
#define MDP_RDMA_DMABUF_CON_3                                  0x288
#define MDP_RDMA_UTRA_H_CON_3                                  0x290
#define MDP_RDMA_ULTRA_TH_LOW_CON_3                            0x298
#define MDP_RDMA_SRC_BASE_0                                    0xf00
#define MDP_RDMA_SRC_BASE_1                                    0xf08
#define MDP_RDMA_SRC_BASE_2                                    0xf10

#define MDP_RDMA_EN_FLD_INTERNAL_DCM_EN                        REG_FLD(20, 4)
#define MDP_RDMA_EN_FLD_ROT_ENABLE                             REG_FLD(1, 0)

#define MDP_RDMA_UFBDC_DCM_EN_FLD_UFBDC_INTERNAL_DCM_EN        REG_FLD(32, 0)

#define MDP_RDMA_RESET_FLD_WARM_RESET                          REG_FLD(1, 0)

#define MDP_RDMA_INTERRUPT_ENABLE_FLD_UNDERRUN_INT_EN          REG_FLD(1, 2)
#define MDP_RDMA_INTERRUPT_ENABLE_FLD_REG_UPDATE_INT_EN        REG_FLD(1, 1)
#define MDP_RDMA_INTERRUPT_ENABLE_FLD_FRAME_COMPLETE_INT_EN    REG_FLD(1, 0)

#define MDP_RDMA_INTERRUPT_STATUS_FLD_UNDERRUN_INT             REG_FLD(1, 2)
#define MDP_RDMA_INTERRUPT_STATUS_FLD_REG_UPDATE_INT           REG_FLD(1, 1)
#define MDP_RDMA_INTERRUPT_STATUS_FLD_FRAME_COMPLETE_INT       REG_FLD(1, 0)

#define MDP_RDMA_CON_FLD_LB_2B_MODE                            REG_FLD(1, 12)
#define MDP_RDMA_CON_FLD_BUFFER_MODE                           REG_FLD(1, 8)
#define MDP_RDMA_CON_FLD_OUTPUT_10B                            REG_FLD(1, 5)
#define MDP_RDMA_CON_FLD_SIMPLE_MODE                           REG_FLD(1, 4)

#define MDP_RDMA_GMCIF_CON_FLD_THROTTLE_PERIOD                 REG_FLD(12, 20)
#define MDP_RDMA_GMCIF_CON_FLD_THROTTLE_EN                     REG_FLD(1, 19)
#define MDP_RDMA_GMCIF_CON_FLD_EXT_ULTRA_EN                    REG_FLD(1, 18)
#define MDP_RDMA_GMCIF_CON_FLD_PRE_ULTRA_EN                    REG_FLD(2, 16)
#define MDP_RDMA_GMCIF_CON_FLD_URGENT_EN                       REG_FLD(2, 14)
#define MDP_RDMA_GMCIF_CON_FLD_ULTRA_EN                        REG_FLD(2, 12)
#define MDP_RDMA_GMCIF_CON_FLD_CHANNEL_BOUNDARY                REG_FLD(2, 10)
#define MDP_RDMA_GMCIF_CON_FLD_WRITE_REQUEST_TYPE              REG_FLD(2, 8)
#define MDP_RDMA_GMCIF_CON_FLD_RD_REQ_TYPE                     REG_FLD(4, 4)
#define MDP_RDMA_GMCIF_CON_FLD_EXT_PREULTRA_EN                 REG_FLD(1, 3)
#define MDP_RDMA_GMCIF_CON_FLD_GC_LAST_DISABLE                 REG_FLD(1, 2)
#define MDP_RDMA_GMCIF_CON_FLD_HG_DISABLE                      REG_FLD(1, 1)
#define MDP_RDMA_GMCIF_CON_FLD_COMMAND_DIV                     REG_FLD(1, 0)

#define MDP_RDMA_SRC_CON_FLD_TOP_BOUNDARY                      REG_FLD(1, 31)
#define MDP_RDMA_SRC_CON_FLD_BOT_BOUNDARY                      REG_FLD(1, 30)
#define MDP_RDMA_SRC_CON_FLD_LEFT_BOUNDARY                     REG_FLD(1, 29)
#define MDP_RDMA_SRC_CON_FLD_RIGHT_BOUNDARY                    REG_FLD(1, 28)
#define MDP_RDMA_SRC_CON_FLD_AVOID_SRAM_DOUBLE_READ            REG_FLD(1, 27)
#define MDP_RDMA_SRC_CON_FLD_VUPSAMPLE_OFF                     REG_FLD(1, 26)
#define MDP_RDMA_SRC_CON_FLD_OUTPUT_ARGB                       REG_FLD(1, 25)
#define MDP_RDMA_SRC_CON_FLD_RING_BUF_READ                     REG_FLD(1, 24)
#define MDP_RDMA_SRC_CON_FLD_BLOCK_10BIT_TILE_MODE             REG_FLD(1, 23)
#define MDP_RDMA_SRC_CON_FLD_BYTE_SWAP                         REG_FLD(1, 20)
#define MDP_RDMA_SRC_CON_FLD_BIT_NUMBER                        REG_FLD(2, 18)
#define MDP_RDMA_SRC_CON_FLD_UNIFORM_CONFIG                    REG_FLD(1, 17)
#define MDP_RDMA_SRC_CON_FLD_IS_Y_LSB                          REG_FLD(1, 16)
#define MDP_RDMA_SRC_CON_FLD_BLOCK                             REG_FLD(1, 15)
#define MDP_RDMA_SRC_CON_FLD_SWAP                              REG_FLD(1, 14)
#define MDP_RDMA_SRC_CON_FLD_VDO_FIELD                         REG_FLD(1, 13)
#define MDP_RDMA_SRC_CON_FLD_VDO_MODE                          REG_FLD(1, 12)
#define MDP_RDMA_SRC_CON_FLD_LOOSE                             REG_FLD(1, 11)
#define MDP_RDMA_SRC_CON_FLD_CUS_REP                           REG_FLD(2, 9)
#define MDP_RDMA_SRC_CON_FLD_COSITE                            REG_FLD(1, 8)
#define MDP_RDMA_SRC_CON_FLD_RGB_PAD                           REG_FLD(1, 7)
#define MDP_RDMA_SRC_CON_FLD_SRC_SWAP                          REG_FLD(3, 4)
#define MDP_RDMA_SRC_CON_FLD_SRC_FORMAT                        REG_FLD(4, 0)

#define MDP_RDMA_COMP_CON_FLD_UFO_DEC_EN                       REG_FLD(1, 31)
#define MDP_RDMA_COMP_CON_FLD_UFO_2V2H_MODE                    REG_FLD(1, 30)
#define MDP_RDMA_COMP_CON_FLD_UFO_OFFSET_MODE                  REG_FLD(1, 29)
#define MDP_RDMA_COMP_CON_FLD_UFO_REMAP_10BIT                  REG_FLD(1, 28)
#define MDP_RDMA_COMP_CON_FLD_LENGTH_TABLE_NOT_REV             REG_FLD(1, 27)
#define MDP_RDMA_COMP_CON_FLD_UFO_DATA_IN_NOT_REV              REG_FLD(1, 26)
#define MDP_RDMA_COMP_CON_FLD_UFO_DATA_OUT_NOT_REV             REG_FLD(1, 25)
#define MDP_RDMA_COMP_CON_FLD_UFO_DCP_EN                       REG_FLD(1, 24)
#define MDP_RDMA_COMP_CON_FLD_UFO_DCP_10BIT                    REG_FLD(1, 23)
#define MDP_RDMA_COMP_CON_FLD_AFBC_EN                          REG_FLD(1, 22)
#define MDP_RDMA_COMP_CON_FLD_AFBC_YUV_TRANSFORM               REG_FLD(1, 21)
#define MDP_RDMA_COMP_CON_FLD_PVRIC_EN                         REG_FLD(1, 20)
#define MDP_RDMA_COMP_CON_FLD_SHORT_BURST                      REG_FLD(1, 19)
#define MDP_RDMA_COMP_CON_FLD_UFBDC_SECURE_MODE                REG_FLD(1, 18)
#define MDP_RDMA_COMP_CON_FLD_UFBDC_HG_DISABLE                 REG_FLD(4, 14)
#define MDP_RDMA_COMP_CON_FLD_HYAFBC_EN                        REG_FLD(1, 13)
#define MDP_RDMA_COMP_CON_FLD_UFBDC_EN                         REG_FLD(1, 12)

#define MDP_RDMA_MF_BKGD_SIZE_IN_BYTE_FLD_MF_BKGD_WB           REG_FLD(23, 0)

#define MDP_RDMA_MF_BKGD_SIZE_IN_PIXEL_FLD_MF_BKGD_WP          REG_FLD(23, 0)

#define MDP_RDMA_MF_SRC_SIZE_FLD_MF_SRC_H                      REG_FLD(15, 16)
#define MDP_RDMA_MF_SRC_SIZE_FLD_MF_SRC_W                      REG_FLD(15, 0)

#define MDP_RDMA_MF_CLIP_SIZE_FLD_MF_CLIP_H                    REG_FLD(15, 16)
#define MDP_RDMA_MF_CLIP_SIZE_FLD_MF_CLIP_W                    REG_FLD(15, 0)

#define MDP_RDMA_MF_OFFSET_1_FLD_MF_OFFSET_H_1                 REG_FLD(6, 16)
#define MDP_RDMA_MF_OFFSET_1_FLD_MF_OFFSET_W_1                 REG_FLD(5, 0)

#define MDP_RDMA_SF_BKGD_SIZE_IN_BYTE_FLD_SF_BKGD_WB           REG_FLD(23, 0)

#define MDP_RDMA_MF_BKGD_H_SIZE_IN_PIXEL_FLD_BKGD_HP        REG_FLD(23, 0)

#define MDP_RDMA_TARGET_LINE_FLD_LINE_THRESHOLD                REG_FLD(15, 17)
#define MDP_RDMA_TARGET_LINE_FLD_TARGET_LINE_EN                REG_FLD(1, 16)

#define MDP_RDMA_SRC_OFFSET_0_FLD_SRC_OFFSET_0                 REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_1_FLD_SRC_OFFSET_1                 REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_2_FLD_SRC_OFFSET_2                 REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_WP_FLD_SRC_OFFSET_WP               REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_HP_FLD_SRC_OFFSET_HP               REG_FLD(32, 0)

#define MDP_RDMA_TRANSFORM_0_FLD_CSC_ENABLE                    REG_FLD(1, 31)
#define MDP_RDMA_TRANSFORM_0_FLD_CSC_FORMAT                    REG_FLD(3, 28)
#define MDP_RDMA_TRANSFORM_0_FLD_int_matrix_sel                REG_FLD(5, 23)
#define MDP_RDMA_TRANSFORM_0_FLD_ext_matrix_en                 REG_FLD(1, 22)
#define MDP_RDMA_TRANSFORM_0_FLD_TRANS_EN                      REG_FLD(1, 16)
#define MDP_RDMA_TRANSFORM_0_FLD_BITEXTEND_WITH_ZERO           REG_FLD(1, 15)

#define MDP_RDMA_DMA_CON_0_FLD_EXTRD_ARB_MAX              REG_FLD(4, 24)
#define MDP_RDMA_DMA_CON_0_FLD_BUF_RESV_SIZE              REG_FLD(8, 16)
#define MDP_RDMA_DMA_CON_0_FLD_ISSUE_REQ_TH               REG_FLD(8, 0)

#define MDP_RDMA_UTRA_H_CON_0_FLD_URGENT_TH_HIGH_OFS_0        REG_FLD(10, 20)
#define MDP_RDMA_UTRA_H_CON_0_FLD_PREUTRA_H_OFS               REG_FLD(10, 10)
#define MDP_RDMA_UTRA_H_CON_0_FLD_ULTRA_TH_HIGH_OFS_0         REG_FLD(10, 0)

#define MDP_RDMA_UTRA_L_CON_0_FLD_URGENT_L_OFS_0    REG_FLD(10, 20)
#define MDP_RDMA_UTRA_L_CON_0_FLD_PREUTRA_L_OFS REG_FLD(10, 10)
#define MDP_RDMA_UTRA_L_CON_0_FLD_ULTRA_L_OFS_0     REG_FLD(10, 0)

#define MDP_RDMA_DMABUF_CON_1_FLD_EXTRD_ARB_MAX_1              REG_FLD(4, 24)
#define MDP_RDMA_DMABUF_CON_1_FLD_BUF_RESV_SIZE_1              REG_FLD(7, 16)
#define MDP_RDMA_DMABUF_CON_1_FLD_ISSUE_REQ_TH_1               REG_FLD(7, 0)

#define MDP_RDMA_ULTRA_TH_HIGH_CON_1_FLD_URGENT_TH_HIGH_OFS_1  REG_FLD(10, 20)
#define MDP_RDMA_ULTRA_TH_HIGH_CON_1_FLD_PRE_ULTRA_TH_HIGH_OFS_1 REG_FLD(10, 10)
#define MDP_RDMA_ULTRA_TH_HIGH_CON_1_FLD_ULTRA_TH_HIGH_OFS_1   REG_FLD(10, 0)

#define MDP_RDMA_ULTRA_TH_LOW_CON_1_FLD_URGENT_TH_LOW_OFS_1    REG_FLD(10, 20)
#define MDP_RDMA_ULTRA_TH_LOW_CON_1_FLD_PRE_ULTRA_TH_LOW_OFS_1 REG_FLD(10, 10)
#define MDP_RDMA_ULTRA_TH_LOW_CON_1_FLD_ULTRA_TH_LOW_OFS_1     REG_FLD(10, 0)

#define MDP_RDMA_DMABUF_CON_2_FLD_EXTRD_ARB_MAX_2              REG_FLD(4, 24)
#define MDP_RDMA_DMABUF_CON_2_FLD_BUF_RESV_SIZE_2              REG_FLD(6, 16)
#define MDP_RDMA_DMABUF_CON_2_FLD_ISSUE_REQ_TH_2               REG_FLD(6, 0)

#define MDP_RDMA_UTRA_H_CON_2_FLD_URGENT_TH_HIGH_OFS_2  REG_FLD(10, 20)
#define MDP_RDMA_UTRA_H_CON_2_FLD_PRE_ULTRA_TH_HIGH_OFS_2 REG_FLD(10, 10)
#define MDP_RDMA_UTRA_H_CON_2_FLD_ULTRA_TH_HIGH_OFS_2   REG_FLD(10, 0)

#define MDP_RDMA_ULTRA_TH_LOW_CON_2_FLD_URGENT_TH_LOW_OFS_2    REG_FLD(10, 20)
#define MDP_RDMA_ULTRA_TH_LOW_CON_2_FLD_PRE_ULTRA_TH_LOW_OFS_2 REG_FLD(10, 10)
#define MDP_RDMA_ULTRA_TH_LOW_CON_2_FLD_ULTRA_TH_LOW_OFS_2     REG_FLD(10, 0)

#define MDP_RDMA_DMABUF_CON_3_FLD_EXTRD_ARB_MAX_3              REG_FLD(4, 24)
#define MDP_RDMA_DMABUF_CON_3_FLD_BUF_RESV_SIZE_3              REG_FLD(6, 16)
#define MDP_RDMA_DMABUF_CON_3_FLD_ISSUE_REQ_TH_3               REG_FLD(6, 0)

#define MDP_RDMA_UTRA_H_CON_3_FLD_URGENT_TH_HIGH_OFS_3  REG_FLD(10, 20)
#define MDP_RDMA_UTRA_H_CON_3_FLD_PRE_ULTRA_TH_HIGH_OFS_3 REG_FLD(10, 10)
#define MDP_RDMA_UTRA_H_CON_3_FLD_ULTRA_TH_HIGH_OFS_3   REG_FLD(10, 0)

#define MDP_RDMA_ULTRA_TH_LOW_CON_3_FLD_URGENT_TH_LOW_OFS_3    REG_FLD(10, 20)
#define MDP_RDMA_ULTRA_TH_LOW_CON_3_FLD_PRE_ULTRA_TH_LOW_OFS_3 REG_FLD(10, 10)
#define MDP_RDMA_ULTRA_TH_LOW_CON_3_FLD_ULTRA_TH_LOW_OFS_3     REG_FLD(10, 0)

#define MDP_RDMA_SRC_BASE_0_FLD_SRC_BASE_0                     REG_FLD(32, 0)

#define MDP_RDMA_SRC_BASE_1_FLD_SRC_BASE_1                     REG_FLD(32, 0)

#define MDP_RDMA_SRC_BASE_2_FLD_SRC_BASE_2                     REG_FLD(32, 0)

#endif /* __MDP_RDMA_REGS_H__ */

