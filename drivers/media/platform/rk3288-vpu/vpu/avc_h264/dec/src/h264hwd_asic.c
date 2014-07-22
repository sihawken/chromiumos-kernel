/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                           --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                  --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Description : Hardware interface read/write
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#include <linux/printk.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>

#include "../include/basetype.h"
#include "../include/h264hwd_regdrv.h"
#include "../include/h264hwd_asic.h"
#include "../include/h264hwd_container.h"
#include "../include/h264hwd_debug.h"
#include "../include/h264hwd_util.h"
/*#include "h264hwd_cabac.h"*/
#include "../include/h264decapi.h"

#include "../include/refbuffer.h"
/*#include "h264_pp_multibuffer.h"*/

/*#include "dwl_linux.h"*/
#include "../../../common/include/vpu.h"
#include "../../../common/include/vpu_def.h"
#include "../include/h264decapi.h"
#include "../include/h264hwd_cavlc.h"

#define SHOW_DECODE_TIME 0

#define ASIC_HOR_MV_MASK		0x07FFFU
#define ASIC_VER_MV_MASK		0x01FFFU

#define ASIC_HOR_MV_OFFSET		17U
#define ASIC_VER_MV_OFFSET		4U

/*_disp_linear_mem   _display_buff[3];*/

static void H264_flush_regs(struct dec_container_t *p_dec_cont);
static void h264_stream_pos_update(struct dec_container_t *p_dec_cont);
static void H264_prepare_cabac_init_tables(
	struct _dec_asic_buffers_t *p_asic_buff);

struct vpumem_linear _display_buff;	/*[3];*/

#define PIPELINE_CONFIG_ENABLE	0
#if PIPELINE_CONFIG_ENABLE
static void pipelineconfig(u32 *h264_regs, u32 memorydispaddr, u32 inwidth,
		    u32 inheight, u32 outwidth, u32 outheight,
		    enum pp_out_format mode);
#endif

const u32 ref_base[16] = {
	HWIF_REFER0_BASE, HWIF_REFER1_BASE, HWIF_REFER2_BASE,
	HWIF_REFER3_BASE, HWIF_REFER4_BASE, HWIF_REFER5_BASE,
	HWIF_REFER6_BASE, HWIF_REFER7_BASE, HWIF_REFER8_BASE,
	HWIF_REFER9_BASE, HWIF_REFER10_BASE, HWIF_REFER11_BASE,
	HWIF_REFER12_BASE, HWIF_REFER13_BASE, HWIF_REFER14_BASE,
	HWIF_REFER15_BASE
};

const u32 ref_field_mode[16] = {
	HWIF_REFER0_FIELD_E, HWIF_REFER1_FIELD_E, HWIF_REFER2_FIELD_E,
	HWIF_REFER3_FIELD_E, HWIF_REFER4_FIELD_E, HWIF_REFER5_FIELD_E,
	HWIF_REFER6_FIELD_E, HWIF_REFER7_FIELD_E, HWIF_REFER8_FIELD_E,
	HWIF_REFER9_FIELD_E, HWIF_REFER10_FIELD_E, HWIF_REFER11_FIELD_E,
	HWIF_REFER12_FIELD_E, HWIF_REFER13_FIELD_E, HWIF_REFER14_FIELD_E,
	HWIF_REFER15_FIELD_E
};

const u32 ref_topc[16] = {
	HWIF_REFER0_TOPC_E, HWIF_REFER1_TOPC_E, HWIF_REFER2_TOPC_E,
	HWIF_REFER3_TOPC_E, HWIF_REFER4_TOPC_E, HWIF_REFER5_TOPC_E,
	HWIF_REFER6_TOPC_E, HWIF_REFER7_TOPC_E, HWIF_REFER8_TOPC_E,
	HWIF_REFER9_TOPC_E, HWIF_REFER10_TOPC_E, HWIF_REFER11_TOPC_E,
	HWIF_REFER12_TOPC_E, HWIF_REFER13_TOPC_E, HWIF_REFER14_TOPC_E,
	HWIF_REFER15_TOPC_E
};

const u32 ref_pic_num[16] = {
	HWIF_REFER0_NBR, HWIF_REFER1_NBR, HWIF_REFER2_NBR,
	HWIF_REFER3_NBR, HWIF_REFER4_NBR, HWIF_REFER5_NBR,
	HWIF_REFER6_NBR, HWIF_REFER7_NBR, HWIF_REFER8_NBR,
	HWIF_REFER9_NBR, HWIF_REFER10_NBR, HWIF_REFER11_NBR,
	HWIF_REFER12_NBR, HWIF_REFER13_NBR, HWIF_REFER14_NBR,
	HWIF_REFER15_NBR
};

/*----------------------------------------------------------------------------
-               reference list initialization
-----------------------------------------------------------------------------*/
#define IS_SHORT_TERM_FRAME(a)	((a)->status[0] == SHORT_TERM && \
				(a)->status[1] == SHORT_TERM)
#define IS_SHORT_TERM_FRAME_F(a)	((a)->status[0] == SHORT_TERM || \
				(a)->status[1] == SHORT_TERM)
#define IS_LONG_TERM_FRAME(a)	((a)->status[0] == LONG_TERM && \
				(a)->status[1] == LONG_TERM)
#define IS_LONG_TERM_FRAME_F(a)	((a)->status[0] == LONG_TERM || \
				(a)->status[1] == LONG_TERM)
#define IS_REF_FRAME(a)		((a)->status[0] && (a)->status[0] != EMPTY && \
				(a)->status[1] && (a)->status[1] != EMPTY)
#define IS_REF_FRAME_F(a)	(((a)->status[0] && \
				(a)->status[0] != EMPTY) || \
				((a)->status[1] && (a)->status[1] != EMPTY))

#define FRAME_POC(a)		MIN((a)->pic_order_cnt[0],\
				(a)->pic_order_cnt[1])
#define FIELD_POC(a)		MIN(((a)->status[0] != EMPTY) ? \
				(a)->pic_order_cnt[0] : 0x7FFFFFFF,\
				((a)->status[1] != EMPTY) ? \
				(a)->pic_order_cnt[1] : 0x7FFFFFFF)

#define INVALID_IDX 0xFFFFFFFF
#define MIN_POC 0x80000000
#define MAX_POC 0x7FFFFFFF

const u32 ref_pic_list0[16] = {
	HWIF_BINIT_RLIST_F0, HWIF_BINIT_RLIST_F1, HWIF_BINIT_RLIST_F2,
	HWIF_BINIT_RLIST_F3, HWIF_BINIT_RLIST_F4, HWIF_BINIT_RLIST_F5,
	HWIF_BINIT_RLIST_F6, HWIF_BINIT_RLIST_F7, HWIF_BINIT_RLIST_F8,
	HWIF_BINIT_RLIST_F9, HWIF_BINIT_RLIST_F10, HWIF_BINIT_RLIST_F11,
	HWIF_BINIT_RLIST_F12, HWIF_BINIT_RLIST_F13, HWIF_BINIT_RLIST_F14,
	HWIF_BINIT_RLIST_F15
};

const u32 ref_pic_list1[16] = {
	HWIF_BINIT_RLIST_B0, HWIF_BINIT_RLIST_B1, HWIF_BINIT_RLIST_B2,
	HWIF_BINIT_RLIST_B3, HWIF_BINIT_RLIST_B4, HWIF_BINIT_RLIST_B5,
	HWIF_BINIT_RLIST_B6, HWIF_BINIT_RLIST_B7, HWIF_BINIT_RLIST_B8,
	HWIF_BINIT_RLIST_B9, HWIF_BINIT_RLIST_B10, HWIF_BINIT_RLIST_B11,
	HWIF_BINIT_RLIST_B12, HWIF_BINIT_RLIST_B13, HWIF_BINIT_RLIST_B14,
	HWIF_BINIT_RLIST_B15
};

const u32 ref_pic_list_p[16] = {
	HWIF_PINIT_RLIST_F0, HWIF_PINIT_RLIST_F1, HWIF_PINIT_RLIST_F2,
	HWIF_PINIT_RLIST_F3, HWIF_PINIT_RLIST_F4, HWIF_PINIT_RLIST_F5,
	HWIF_PINIT_RLIST_F6, HWIF_PINIT_RLIST_F7, HWIF_PINIT_RLIST_F8,
	HWIF_PINIT_RLIST_F9, HWIF_PINIT_RLIST_F10, HWIF_PINIT_RLIST_F11,
	HWIF_PINIT_RLIST_F12, HWIF_PINIT_RLIST_F13, HWIF_PINIT_RLIST_F14,
	HWIF_PINIT_RLIST_F15
};

const u32 cabac_init_values[4 * 460 * 2 / 4] = {
	0x14f10236, 0x034a14f1, 0x0236034a, 0xe47fe968, 0xfa35ff36, 0x07330000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x0029003f, 0x003f003f, 0xf7530456, 0x0061f948, 0x0d29033e, 0x000b0137,
	0x0045ef7f, 0xf3660052, 0xf94aeb6b, 0xe57fe17f, 0xe87fee5f, 0xe57feb72,
	0xe27fef7b, 0xf473f07a, 0xf573f43f, 0xfe44f154, 0xf368fd46, 0xf85df65a,
	0xe27fff4a, 0xfa61f95b, 0xec7ffc38, 0xfb52f94c, 0xea7df95d, 0xf557fd4d,
	0xfb47fc3f, 0xfc44f454, 0xf93ef941, 0x083d0538, 0xfe420140, 0x003dfe4e,
	0x01320734, 0x0a23002c, 0x0b26012d, 0x002e052c, 0x1f110133, 0x07321c13,
	0x10210e3e, 0xf36cf164, 0xf365f35b, 0xf45ef658, 0xf054f656, 0xf953f357,
	0xed5e0146, 0x0048fb4a, 0x123bf866, 0xf164005f, 0xfc4b0248, 0xf54bfd47,
	0x0f2ef345, 0x003e0041, 0x1525f148, 0x09391036, 0x003e0c48, 0x18000f09,
	0x08190d12, 0x0f090d13, 0x0a250c12, 0x061d1421, 0x0f1e042d, 0x013a003e,
	0x073d0c26, 0x0b2d0f27, 0x0b2a0d2c, 0x102d0c29, 0x0a311e22, 0x122a0a37,
	0x1133112e, 0x00591aed, 0x16ef1aef, 0x1ee71cec, 0x21e925e5, 0x21e928e4,
	0x26ef21f5, 0x28f129fa, 0x26012911, 0x1efa1b03, 0x1a1625f0, 0x23fc26f8,
	0x26fd2503, 0x26052a00, 0x23102716, 0x0e301b25, 0x153c0c44, 0x0261fd47,
	0xfa2afb32, 0xfd36fe3e, 0x003a013f, 0xfe48ff4a, 0xf75bfb43, 0xfb1bfd27,
	0xfe2c002e, 0xf040f844, 0xf64efa4d, 0xf656f45c, 0xf137f63c, 0xfa3efc41,
	0xf449f84c, 0xf950f758, 0xef6ef561, 0xec54f54f, 0xfa49fc4a, 0xf356f360,
	0xf561ed75, 0xf84efb21, 0xfc30fe35, 0xfd3ef347, 0xf64ff456, 0xf35af261,
	0x0000fa5d, 0xfa54f84f, 0x0042ff47, 0x003efe3c, 0xfe3bfb4b, 0xfd3efc3a,
	0xf742ff4f, 0x00470344, 0x0a2cf93e, 0x0f240e28, 0x101b0c1d, 0x012c1424,
	0x1220052a, 0x01300a3e, 0x112e0940, 0xf468f561, 0xf060f958, 0xf855f955,
	0xf755f358, 0x0442fd4d, 0xfd4cfa4c, 0x0a3aff4c, 0xff53f963, 0xf25f025f,
	0x004cfb4a, 0x0046f54b, 0x01440041, 0xf249033e, 0x043eff44, 0xf34b0b37,
	0x05400c46, 0x0f060613, 0x07100c0e, 0x120d0d0b, 0x0d0f0f10, 0x0c170d17,
	0x0f140e1a, 0x0e2c1128, 0x112f1811, 0x15151916, 0x1f1b161d, 0x13230e32,
	0x0a39073f, 0xfe4dfc52, 0xfd5e0945, 0xf46d24dd, 0x24de20e6, 0x25e22ce0,
	0x22ee22f1, 0x28f121f9, 0x23fb2100, 0x2602210d, 0x17230d3a, 0x1dfd1a00,
	0x161e1ff9, 0x23f122fd, 0x220324ff, 0x2205200b, 0x2305220c, 0x270b1e1d,
	0x221a1d27, 0x13421f15, 0x1f1f1932, 0xef78ec70, 0xee72f555, 0xf15cf259,
	0xe647f151, 0xf2500044, 0xf246e838, 0xe944e832, 0xf54a17f3, 0x1af328f1,
	0x31f22c03, 0x2d062c22, 0x21361352, 0xfd4bff17, 0x0122012b, 0x0036fe37,
	0x003d0140, 0x0044f75c, 0xf26af361, 0xf15af45a, 0xee58f649, 0xf74ff256,
	0xf649f646, 0xf645fb42, 0xf740fb3a, 0x023b15f6, 0x18f51cf8, 0x1cff1d03,
	0x1d092314, 0x1d240e43, 0x14f10236, 0x034a14f1, 0x0236034a, 0xe47fe968,
	0xfa35ff36, 0x07331721, 0x17021500, 0x01090031, 0xdb760539, 0xf34ef541,
	0x013e0c31, 0xfc491132, 0x1240092b, 0x1d001a43, 0x105a0968, 0xd27fec68,
	0x0143f34e, 0xf541013e, 0xfa56ef5f, 0xfa3d092d, 0xfd45fa51, 0xf5600637,
	0x0743fb56, 0x0258003a, 0xfd4cf65e, 0x05360445, 0xfd510058, 0xf943fb4a,
	0xfc4afb50, 0xf948013a, 0x0029003f, 0x003f003f, 0xf7530456, 0x0061f948,
	0x0d29033e, 0x002dfc4e, 0xfd60e57e, 0xe462e765, 0xe943e452, 0xec5ef053,
	0xea6eeb5b, 0xee66f35d, 0xe37ff95c, 0xfb59f960, 0xf36cfd2e, 0xff41ff39,
	0xf75dfd4a, 0xf75cf857, 0xe97e0536, 0x063c063b, 0x0645ff30, 0x0044fc45,
	0xf858fe55, 0xfa4eff4b, 0xf94d0236, 0x0532fd44, 0x0132062a, 0xfc51013f,
	0xfc460043, 0x0239fe4c, 0x0b230440, 0x013d0b23, 0x12190c18, 0x0d1d0d24,
	0xf65df949, 0xfe490d2e, 0x0931f964, 0x09350235, 0x0535fe3d, 0x00380038,
	0xf33ffb3c, 0xff3e0439, 0xfa450439, 0x0e270433, 0x0d440340, 0x013d093f,
	0x07321027, 0x052c0434, 0x0b30fb3c, 0xff3b003b, 0x1621052c, 0x0e2bff4e,
	0x003c0945, 0x0b1c0228, 0x032c0031, 0x002e022c, 0x0233002f, 0x0427023e,
	0x062e0036, 0x0336023a, 0x043f0633, 0x06390735, 0x06340637, 0x0b2d0e24,
	0x0835ff52, 0x0737fd4e, 0x0f2e161f, 0xff541907, 0x1ef91c03, 0x1c042000,
	0x22ff1e06, 0x1e062009, 0x1f131a1b, 0x1a1e2514, 0x1c221146, 0x0143053b,
	0x0943101e, 0x12201223, 0x161d181f, 0x1726122b, 0x14290b3f, 0x093b0940,
	0xff5efe59, 0xf76cfa4c, 0xfe2c002d, 0x0034fd40, 0xfe3bfc46, 0xfc4bf852,
	0xef66f74d, 0x0318002a, 0x00300037, 0xfa3bf947, 0xf453f557, 0xe277013a,
	0xfd1dff24, 0x0126022b, 0xfa37003a, 0x0040fd4a, 0xf65a0046, 0xfc1d051f,
	0x072a013b, 0xfe3afd48, 0xfd51f561, 0x003a0805, 0x0a0e0e12, 0x0d1b0228,
	0x003afd46, 0xfa4ff855, 0x0000f36a, 0xf06af657, 0xeb72ee6e, 0xf262ea6e,
	0xeb6aee67, 0xeb6be96c, 0xe670f660, 0xf45ffb5b, 0xf75dea5e, 0xfb560943,
	0xfc50f655, 0xff46073c, 0x093a053d, 0x0c320f32, 0x12311136, 0x0a29072e,
	0xff330731, 0x08340929, 0x062f0237, 0x0d290a2c, 0x06320535, 0x0d31043f,
	0x0640fe45, 0xfe3b0646, 0x0a2c091f, 0x0c2b0335, 0x0e220a26, 0xfd340d28,
	0x1120072c, 0x07260d32, 0x0a391a2b, 0x0e0b0b0e, 0x090b120b, 0x150917fe,
	0x20f120f1, 0x22eb27e9, 0x2adf29e1, 0x2ee426f4, 0x151d2de8, 0x35d330e6,
	0x41d52bed, 0x27f61e09, 0x121a141b, 0x0039f252, 0xfb4bed61, 0xdd7d1b00,
	0x1c001ffc, 0x1b062208, 0x1e0a1816, 0x21131620, 0x1a1f1529, 0x1a2c172f,
	0x10410e47, 0x083c063f, 0x11411518, 0x17141a17, 0x1b201c17, 0x1c181728,
	0x18201c1d, 0x172a1339, 0x1635163d, 0x0b560c28, 0x0b330e3b, 0xfc4ff947,
	0xfb45f746, 0xf842f644, 0xed49f445, 0xf046f143, 0xec3eed46, 0xf042ea41,
	0xec3f09fe, 0x1af721f7, 0x27f929fe, 0x2d033109, 0x2d1b243b, 0xfa42f923,
	0xf92af82d, 0xfb30f438, 0xfa3cfb3e, 0xf842f84c, 0xfb55fa51, 0xf64df951,
	0xef50ee49, 0xfc4af653, 0xf747f743, 0xff3df842, 0xf242003b, 0x023b15f3,
	0x21f227f9, 0x2efe3302, 0x3c063d11, 0x37222a3e, 0x14f10236, 0x034a14f1,
	0x0236034a, 0xe47fe968, 0xfa35ff36, 0x07331619, 0x22001000, 0xfe090429,
	0xe3760241, 0xfa47f34f, 0x05340932, 0xfd460a36, 0x1a221316, 0x28003902,
	0x29241a45, 0xd37ff165, 0xfc4cfa47, 0xf34f0534, 0x0645f35a, 0x0034082b,
	0xfe45fb52, 0xf660023b, 0x024bfd57, 0xfd640138, 0xfd4afa55, 0x003bfd51,
	0xf956fb5f, 0xff42ff4d, 0x0146fe56, 0xfb48003d, 0x0029003f, 0x003f003f,
	0xf7530456, 0x0061f948, 0x0d29033e, 0x0d0f0733, 0x0250d97f, 0xee5bef60,
	0xe651dd62, 0xe866e961, 0xe577e863, 0xeb6eee66, 0xdc7f0050, 0xfb59f95e,
	0xfc5c0027, 0x0041f154, 0xdd7ffe49, 0xf468f75b, 0xe17f0337, 0x07380737,
	0x083dfd35, 0x0044f94a, 0xf758f367, 0xf35bf759, 0xf25cf84c, 0xf457e96e,
	0xe869f64e, 0xec70ef63, 0xb27fba7f, 0xce7fd27f, 0xfc42fb4e, 0xfc47f848,
	0x023bff37, 0xf946fa4b, 0xf859de77, 0xfd4b2014, 0x1e16d47f, 0x0036fb3d,
	0x003aff3c, 0xfd3df843, 0xe754f24a, 0xfb410534, 0x0239003d, 0xf745f546,
	0x1237fc47, 0x003a073d, 0x09291219, 0x0920052b, 0x092f002c, 0x0033022e,
	0x1326fc42, 0x0f260c2a, 0x09220059, 0x042d0a1c, 0x0a1f21f5, 0x34d5120f,
	0x1c0023ea, 0x26e72200, 0x27ee20f4, 0x66a20000, 0x38f121fc, 0x1d0a25fb,
	0x33e327f7, 0x34de45c6, 0x43c12cfb, 0x200737e3, 0x20010000, 0x1b2421e7,
	0x22e224e4, 0x26e426e5, 0x22ee23f0, 0x22f220f8, 0x25fa2300, 0x1e0a1c12,
	0x1a191d29, 0x004b0248, 0x084d0e23, 0x121f1123, 0x151e112d, 0x142a122d,
	0x1b1a1036, 0x07421038, 0x0b490a43, 0xf674e970, 0xf147f93d, 0x0035fb42,
	0xf54df750, 0xf754f657, 0xde7feb65, 0xfd27fb35, 0xf93df54b, 0xf14def5b,
	0xe76be76f, 0xe47af54c, 0xf62cf634, 0xf639f73a, 0xf048f945, 0xfc45fb4a,
	0xf7560242, 0xf7220120, 0x0b1f0534, 0xfe37fe43, 0x0049f859, 0x03340704,
	0x0a081108, 0x10130325, 0xff3dfb49, 0xff46fc4e, 0x0000eb7e, 0xe97cec6e,
	0xe67ee77c, 0xef69e579, 0xe575ef66, 0xe675e574, 0xdf7af65f, 0xf264f85f,
	0xef6fe472, 0xfa59fe50, 0xfc52f755, 0xf851ff48, 0x05400143, 0x09380045,
	0x01450745, 0xf945fa43, 0xf04dfe40, 0x023dfa43, 0xfd400239, 0xfd41fd42,
	0x003e0933, 0xff42fe47, 0xfe4bff46, 0xf7480e3c, 0x1025002f, 0x12230b25,
	0x0c290a29, 0x02300c29, 0x0d29003b, 0x03321328, 0x03421232, 0x13fa12fa,
	0x0e001af4, 0x1ff021e7, 0x21ea25e4, 0x27e22ae2, 0x2fd62ddc, 0x31de29ef,
	0x200945b9, 0x3fc142c0, 0x4db636d9, 0x34dd29f6, 0x240028ff, 0x1e0e1c1a,
	0x17250c37, 0x0b4125df, 0x27dc28db, 0x26e22edf, 0x2ae228e8, 0x31e326f4,
	0x28f626fd, 0x2efb1f14, 0x1d1e192c, 0x0c300b31, 0x1a2d1616, 0x17161b15,
	0x21141a1c, 0x1e181b22, 0x122a1927, 0x12320c46, 0x15360e47, 0x0b531920,
	0x15311536, 0xfb55fa51, 0xf64df951, 0xef50ee49, 0xfc4af653, 0xf747f743,
	0xff3df842, 0xf242003b, 0x023b11f6, 0x20f32af7, 0x31fb3500, 0x4003440a,
	0x421b2f39, 0xfb470018, 0xff24fe2a, 0xfe34f739, 0xfa3ffc41, 0xfc43f952,
	0xfd51fd4c, 0xf948fa4e, 0xf448f244, 0xfd46fa4c, 0xfb42fb3e, 0x0039fc3d,
	0xf73c0136, 0x023a11f6, 0x20f32af7, 0x31fb3500, 0x4003440a, 0x421b2f39,
	0x14f10236, 0x034a14f1, 0x0236034a, 0xe47fe968, 0xfa35ff36, 0x07331d10,
	0x19000e00, 0xf633fd3e, 0xe5631a10, 0xfc55e866, 0x05390639, 0xef490e39,
	0x1428140a, 0x1d003600, 0x252a0c61, 0xe07fea75, 0xfe4afc55, 0xe8660539,
	0xfa5df258, 0xfa2c0437, 0xf559f167, 0xeb741339, 0x143a0454, 0x0660013f,
	0xfb55f36a, 0x053f064b, 0xfd5aff65, 0x0337fc4f, 0xfe4bf461, 0xf932013c,
	0x0029003f, 0x003f003f, 0xf7530456, 0x0061f948, 0x0d29033e, 0x0722f758,
	0xec7fdc7f, 0xef5bf25f, 0xe754e756, 0xf459ef5b, 0xe17ff24c, 0xee67f35a,
	0xdb7f0b50, 0x054c0254, 0x054efa37, 0x043df253, 0xdb7ffb4f, 0xf568f55b,
	0xe27f0041, 0xfe4f0048, 0xfc5cfa38, 0x0344f847, 0xf362fc56, 0xf458fb52,
	0xfd48fc43, 0xf848f059, 0xf745ff3b, 0x05420439, 0xfc47fe47, 0x023aff4a,
	0xfc2cff45, 0x003ef933, 0xfc2ffa2a, 0xfd29fa35, 0x084cf74e, 0xf5530934,
	0x0043fb5a, 0x0143f148, 0xfb4bf850, 0xeb53eb40, 0xf31fe740, 0xe35e094b,
	0x113ff84a, 0xfb23fe1b, 0x0d5b0341, 0xf945084d, 0xf642033e, 0xfd44ec51,
	0x001e0107, 0xfd17eb4a, 0x1042e97c, 0x11252cee, 0x32deea7f, 0x0427002a,
	0x07220b1d, 0x081f0625, 0x072a0328, 0x08210d2b, 0x0d24042f, 0x0337023a,
	0x063c082c, 0x0b2c0e2a, 0x07300438, 0x04340d25, 0x0931133a, 0x0a300c2d,
	0x00451421, 0x083f23ee, 0x21e71cfd, 0x180a1b00, 0x22f234d4, 0x27e81311,
	0x1f19241d, 0x1821220f, 0x1e141649, 0x1422131f, 0x1b2c1310, 0x0f240f24,
	0x151c1915, 0x1e141f0c, 0x1b10182a, 0x005d0e38, 0x0f391a26, 0xe87fe873,
	0xea52f73e, 0x0035003b, 0xf255f359, 0xf35ef55c, 0xe37feb64, 0xf239f443,
	0xf547f64d, 0xeb55f058, 0xe968f162, 0xdb7ff652, 0xf830f83d, 0xf842f946,
	0xf24bf64f, 0xf753f45c, 0xee6cfc4f, 0xea45f04b, 0xfe3a013a, 0xf34ef753,
	0xfc51f363, 0xf351fa26, 0xf33efa3a, 0xfe3bf049, 0xf64cf356, 0xf753f657,
	0x0000ea7f, 0xe77fe778, 0xe57fed72, 0xe975e776, 0xe675e871, 0xe476e178,
	0xdb7cf65e, 0xf166f663, 0xf36ace7f, 0xfb5c1139, 0xfb56f35e, 0xf45bfe4d,
	0x0047ff49, 0x0440f951, 0x05400f39, 0x01430044, 0xf6430144, 0x004d0240,
	0x0044fb4e, 0x0737053b, 0x02410e36, 0x0f2c053c, 0x0246fe4c, 0xee560c46,
	0x0540f446, 0x0b370538, 0x00450241, 0xfa4a0536, 0x0736fa4c, 0xf552fe4d,
	0xfe4d192a, 0x11f310f7, 0x11f41beb, 0x25e229d8, 0x2ad730d1, 0x27e02ed8,
	0x34cd2ed7, 0x34d92bed, 0x200b3dc9, 0x38d23ece, 0x51bd2dec, 0x23fe1c0f,
	0x22012701, 0x1e111426, 0x122d0f36, 0x004f24f0, 0x25f225ef, 0x2001220f,
	0x1d0f1819, 0x22161f10, 0x23121f1c, 0x2129241c, 0x1b2f153e, 0x121f131a,
	0x24181817, 0x1b10181e, 0x1f1d1629, 0x162a103c, 0x0f340e3c, 0x034ef07b,
	0x15351638, 0x193d1521, 0x1332113d, 0xfd4ef84a, 0xf748f648, 0xee4bf447,
	0xf53ffb46, 0xef4bf248, 0xf043f835, 0xf23bf734, 0xf54409fe, 0x1ef61ffc,
	0x21ff2107, 0x1f0c2517, 0x1f261440, 0xf747f925, 0xf82cf531, 0xf638f43b,
	0xf83ff743, 0xfa44f64f, 0xfd4ef84a, 0xf748f648, 0xee4bf447, 0xf53ffb46,
	0xef4bf248, 0xf043f835, 0xf23bf734, 0xf54409fe, 0x1ef61ffc, 0x21ff2107,
	0x1f0c2517, 0x1f261440
};

/*----------------------------------------------------------------------------
-    _function name : _allocate_asic_buffers
-    _description   :
-
-    _return type   : s32
-    _argument      : _dec_asic_buffers_t *asic_buff
-    _argument      : u32 mbs
-----------------------------------------------------------------------------*/
u32 _allocate_asic_buffers(struct dec_container_t *p_dec_cont,
			   struct _dec_asic_buffers_t *asic_buff, u32 mbs)
{
	s32 ret = 0;
	u32 tmp;

	if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE) {
		tmp = ASIC_CABAC_INIT_BUFFER_SIZE + ASIC_SCALING_LIST_SIZE +
		    ASIC_POC_BUFFER_SIZE;
		ret |= vpu_malloc_linear(&asic_buff[0].cabac_init, tmp);
		if (ret == 0)
			H264_prepare_cabac_init_tables(asic_buff);
	}

	if (p_dec_cont->ref_buf_support) {
		_refbu_init(&p_dec_cont->ref_buffer_ctrl, DEC_X170_MODE_H264,
			    p_dec_cont->storage.active_sps->pic_width_in_mbs,
			    p_dec_cont->storage.active_sps->pic_height_in_mbs,
			    p_dec_cont->ref_buf_support);
	}

	if (ret != 0)
		return 1;
	else
		return 0;
}

/*----------------------------------------------------------------------------
-    function name : _release_asic_buffers
-    description   :
-
-    return type   : void
-    argument      : _dec_asic_buffers_t *asic_buff
-----------------------------------------------------------------------------*/
void _release_asic_buffers(struct _dec_asic_buffers_t *asic_buff)
{
	if (asic_buff[0].cabac_init.vir_addr != NULL) {
		vpu_free_linear(&asic_buff[0].cabac_init);
		asic_buff[0].cabac_init.vir_addr = NULL;
	}
}

static int process_cavlc_4k(struct dec_container_t *p_dec_cont,
			    struct seq_param_set_t *p_seq_param_set,
			    struct pic_param_set_t *p_pic_param_set)
{
	int i;
	struct strm_data_t *p_strm_data = &p_dec_cont->storage.strm_cavlc;
	struct nal_unit_t *p_nal_unit = &p_dec_cont->storage.nal_unit;
	int num_ref_frames =
	    p_dec_cont->storage.dpb->num_ref_frames;
	int tmp, cavlc_decode = 0;

	u32 *h264regtmp = kzalloc(DEC_X170_REGISTERS * sizeof(u32), GFP_KERNEL);
	if (h264regtmp == NULL) {
		VPU_DRV_ERR("allocate failed\n");
		return -1;
	}
	/*      break;*/
	if (!p_pic_param_set->entropy_coding_mode_flag &&
	    (p_seq_param_set->pic_width_in_mbs *
	     p_seq_param_set->pic_height_in_mbs > 8192)) {
		struct slice_header_t *_slicehead_cavlc =
		    kzalloc(sizeof(struct slice_header_t), GFP_KERNEL);
		int skip_run_tmp[24] = { 0 };
		int skip_run_num = 0;
		int frame_last_mb = 0;
		int is_last_mb = 0;
#define MAX_NNZ_SIZE (1024*8)
		u8 *non_zero_count = NULL;

		if (_slicehead_cavlc == NULL) {
			VPU_DRV_ERR("allocate failed\n");
			kfree(h264regtmp);
			return -1;
		}

		non_zero_count = vmalloc(MAX_NNZ_SIZE);
		if (NULL != non_zero_count) {
			tmp = h264bsd_decode_cavlc(p_strm_data,
						   p_seq_param_set,
						   p_pic_param_set,
						   _slicehead_cavlc,
						   p_nal_unit,
						   num_ref_frames,
						   skip_run_tmp,
						   non_zero_count,
						   &skip_run_num,
						   &frame_last_mb);
			VPU_DRV_PRT(4, "skip_run_num=%d, frame_last_mb=%d",
				    skip_run_num, frame_last_mb);
			for (i = 0; i < skip_run_num; i++) {
				VPU_DRV_PRT(4,
					    "mb_skip_run=%d,"
					    "start_bit_offset=%d,"
					    "aft_bit_offset=%d",
					    skip_run_tmp[i * 3 + 0],
					    skip_run_tmp[i * 3 + 1],
					    skip_run_tmp[i * 3 + 2]);
			}
			vfree(non_zero_count);
			non_zero_count = NULL;
		}
#if SHOW_DECODE_TIME
		gettimeofday(&sum_tv2, NULL);
		{
			int32_t deat =
			    sum_tv2.tv_usec - sum_tv1.tv_usec;
			if (deat < 0)
				deat = 1000 + deat / 1000;
			else
				deat = deat / 1000;
			ALOGE("cavlc_decode 0 deat = %d ms\n", deat);
		}
#endif
		if (skip_run_num) {
			u8 strm[8 * 32];
			int strmbitlen[8];	/*creat stream len*/
			int mb_skip_run = 0;	/*skip run value*/
			int start_bit_offset = 0;/*bit offset start skip run*/
			int aft_bit_offset = 0;	/*bit offset after skip run*/

			int num_refidx0;
			int num_refidx1;
			int mbtype =
				IS_B_SLICE(_slicehead_cavlc->slice_type)
					? 3 : 0;
			int mvdxL0 = 0;
			int mvdyL0 = 0;

			memset(strm, 0, sizeof(strm));
			memset(strmbitlen, 0, sizeof(strmbitlen));

			if (_slicehead_cavlc->num_ref_idx_active_override_flag)
				num_refidx0 =
				    _slicehead_cavlc->num_ref_idx_l0_active;
			else
				num_refidx0 =
				    p_pic_param_set->num_ref_idx_l0_active;
			if (_slicehead_cavlc->
			    num_ref_idx_active_override_flag &&
			    IS_B_SLICE(_slicehead_cavlc->slice_type))
				num_refidx1 =
				    _slicehead_cavlc->num_ref_idx_l1_active;
			else
				num_refidx1 =
				    p_pic_param_set->num_ref_idx_l1_active;

			for (i = 0; i < skip_run_num; i++) {
				mb_skip_run = skip_run_tmp[i * 3 + 0];
				start_bit_offset = skip_run_tmp[i * 3 + 1];
				aft_bit_offset = skip_run_tmp[i * 3 + 2];
				is_last_mb = (frame_last_mb &&
					      (i == (skip_run_num - 1)));

				if (num_refidx0 == 1 ||
				    IS_B_SLICE(_slicehead_cavlc->slice_type))
					h264_cavlc_creat_stream
					    (&strm[i * 32],
					     &strmbitlen[i],
					     mb_skip_run,
					     num_refidx0,
					     num_refidx1,
					     (start_bit_offset &
					      7),
					     (aft_bit_offset &
					      7), mbtype,
					     mvdxL0, mvdyL0,
					     is_last_mb);
				else
					h264_cavlc_creat_stream_active_not_zero
					    (&strm[i * 32],
					     &strmbitlen[i],
					     mb_skip_run,
					     num_refidx0,
					     num_refidx1,
					     (start_bit_offset &
					      7),
					     (aft_bit_offset &
					      7), mbtype,
					     mvdxL0, mvdyL0,
					     is_last_mb);
				VPU_DRV_PRT(4, "strmbitlen[%d]=%d",
					    i, strmbitlen[i]);
			}

#if SHOW_DECODE_TIME
			gettimeofday(&sum_tv3, NULL);
			{
				int32_t deat =
				    sum_tv3.tv_usec -
				    sum_tv2.tv_usec;
				if (deat < 0) {
					deat =
					    1000 + deat / 1000;
				} else {
					deat = deat / 1000;
				}
				VPU_DRV_DBG("cavlc_decode 1 deat = %d ms\n",
					    deat);
			}
#endif
			h264dec_cavlc_add__stream(p_strm_data,
						  strm, 32,
						  strmbitlen,
						  skip_run_tmp,
						  skip_run_num);

#if SHOW_DECODE_TIME
			gettimeofday(&sum_tv4, NULL);
			{
				int32_t deat =
				    sum_tv4.tv_usec -
				    sum_tv3.tv_usec;
				if (deat < 0) {
					deat =
					    1000 + deat / 1000;
				} else {
					deat = deat / 1000;
				}
				VPU_DRV_DBG("cavlc_decode 2 deat = %d ms\n",
					    deat);
			}
#endif
			tmp = 0;
			for (i = 0; i < skip_run_num; i++)
				tmp += strmbitlen[i];
			cavlc_decode = (0x4567 + (tmp << 16));

			vpu_mem_clean(p_dec_cont->stream_mem);
			p_dec_cont->hw_length +=
			    (((cavlc_decode >> 16) + 7) / 8);

			_set_dec_register(h264regtmp,
					  HWIF_STREAM_LEN,
					  p_dec_cont->
					  hw_length);
			VPU_DRV_DBG("cavlc_decode=0x%x\n" cavlc_decode);
			VPU_DRV_DBG("p_dec_cont->hw_length=%d\n",
				    p_dec_cont->hw_length);

#if SHOW_DECODE_TIME
			gettimeofday(&sum_tv5, NULL);
			{
				int32_t deat =
				    sum_tv5.tv_usec -
				    sum_tv4.tv_usec;
				if (deat < 0)
					deat =
					    1000 + deat / 1000;
				else
					deat = deat / 1000;
				VPU_DRV_DBG
				    ("cavlc_decode 3 deat = %d ms\n",
				     deat);
			}
#endif
		}
		kfree(_slicehead_cavlc);
	}

	memcpy(p_dec_cont->h264_regs, h264regtmp,
	       DEC_X170_REGISTERS * sizeof(u32));

	kfree(h264regtmp);

	return 0;
}

/*----------------------------------------------------------------------------
-    function name : H264_run_asic
-    description   :
-
-    return type   : hw status
-    argument      : _dec_asic_buffers_t *p_asic_buff
-----------------------------------------------------------------------------*/
u32 H264_run_asic(struct dec_container_t *p_dec_cont,
		  struct _dec_asic_buffers_t *p_asic_buff)
{
	const struct seq_param_set_t *p_sps = p_dec_cont->storage.active_sps;
	const struct slice_header_t *p_slice_header =
		p_dec_cont->storage.slice_header;
	const struct pic_param_set_t *p_pps = p_dec_cont->storage.active_pps;
	const struct dpb_storage_t *dpb = p_dec_cont->storage.dpb;
	u32 *h264regtmp = kzalloc(DEC_X170_REGISTERS * sizeof(u32),
			  GFP_KERNEL);
	u32 asic_status = 0;
	s32 ret = 0;
	u32 i, run_hard_times;
	struct seq_param_set_t *p_seq_param_set = NULL;
	struct pic_param_set_t *p_pic_param_set = NULL;

	if (h264regtmp == NULL) {
		VPU_DRV_ERR("allocate failed\n");
		return -1;
	}

	for (i = 0; i < 16; i++) {
		if ((i < dpb->dpb_size) && p_asic_buff->ref_pic_list[i])
			_set_dec_register(p_dec_cont->h264_regs, ref_base[i],
					  p_asic_buff->ref_pic_list[i]);
		else
			_set_dec_register(p_dec_cont->h264_regs, ref_base[i],
					  p_asic_buff->out_phy_addr);
	}

	/* inter-view reference picture */
	if (p_dec_cont->storage.view && p_dec_cont->storage.inter_view_ref) {
		_set_dec_register(p_dec_cont->h264_regs, HWIF_INTER_VIEW_BASE,
				  p_dec_cont->storage.dpbs[0]->
				  current_phy_addr);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFER_VALID_E,
				  _get_dec_register(p_dec_cont->h264_regs,
						    HWIF_REFER_VALID_E) |
				  (p_slice_header->
				   field_pic_flag ? 0x3 : 0x10000));
	}
	_set_dec_register(p_dec_cont->h264_regs, HWIF_MVC_E,
			  p_dec_cont->storage.view != 0);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_FILTERING_DIS,
			  p_asic_buff->filter_disable);

	if (p_slice_header->field_pic_flag &&
	    p_slice_header->bottom_field_flag) {
		if (!vpu_mem_judge_iommu()) {
			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_DEC_OUT_BASE,
					  p_asic_buff->out_phy_addr +
					  p_sps->pic_width_in_mbs * 16);
		} else {
			if (p_asic_buff->out_phy_addr >= 1024 ||
			    p_sps->pic_width_in_mbs * 16 >= 0x400000) {
				VPU_DRV_ERR("enable iommu, fatal error!!!\n");
				return -1;
			}
			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_DEC_OUT_BASE,
					  p_asic_buff->out_phy_addr |
					  (p_sps->pic_width_in_mbs*16) << 10);
		}
	} else {
		_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUT_BASE,
				  p_asic_buff->out_phy_addr);
	}

	_set_dec_register(p_dec_cont->h264_regs, HWIF_CH_QP_OFFSET,
			  p_asic_buff->chroma_qp_index_offset);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_CH_QP_OFFSET2,
			  p_asic_buff->chroma_qp_index_offset2);

	{
		/* new 8190 stuff (not used/ignored in 6731) */
		if (p_dec_cont->h264_profile_support == H264_BASELINE_PROFILE)
			/* leave high profile stuff disabled */
			goto skipped_high_profile;

		/* direct mv writing not enabled if HW config says that
		 * SW_DEC_H264_PROF="10" */
		if (p_asic_buff->enable_dmv_and_poc &&
		    p_dec_cont->h264_profile_support != 2) {
			u32 dir_mv_offset;

			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_WRITE_MVS_E,
					  p_dec_cont->storage.
					  prev_nal_unit->nal_ref_idc != 0);

			dir_mv_offset = dpb->dir_mv_offset +
			    (p_slice_header->bottom_field_flag
			     ? (dpb->pic_size_in_mbs * 32) : 0);

			/*
			   ASSERT(p_asic_buff->out_buffer->bus_address ==
			  dpb->buffer[dpb->current_out_pos].data->bus_address);
			 */

			if (!vpu_mem_judge_iommu()) {
				_set_dec_register(p_dec_cont->h264_regs,
						  HWIF_DIR_MV_BASE,
						  p_asic_buff->out_phy_addr +
						  dir_mv_offset);
			} else {
				if (p_asic_buff->out_phy_addr >= 1024 ||
				    (dir_mv_offset >> 4) >= 0x400000) {
					VPU_DRV_ERR("mmu-en, fatal error!\n");
					return -1;
				}
				_set_dec_register(p_dec_cont->h264_regs,
						  HWIF_DIR_MV_BASE,
						  p_asic_buff->out_phy_addr |
						  (dir_mv_offset << 6));
			}
		}

		_set_dec_register(p_dec_cont->h264_regs, HWIF_DIR_8X8_INFER_E,
				  p_sps->direct8x8_inference_flag);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_WEIGHT_PRED_E,
				  p_pps->weighted_pred_flag);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_WEIGHT_BIPR_IDC,
				  p_pps->weighted_bi_pred_idc);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFIDX1_ACTIVE,
				  p_pps->num_ref_idx_l1_active);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_FIELDPIC_FLAG_E,
				  !p_sps->frm_mbs_only_flag);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_PIC_INTERLACE_E,
				  !p_sps->frm_mbs_only_flag &&
				  (p_sps->mb_adaptive_frame_field_flag ||
				   p_slice_header->field_pic_flag));

		_set_dec_register(p_dec_cont->h264_regs, HWIF_PIC_FIELDMODE_E,
				  p_slice_header->field_pic_flag);

		VPU_DRV_PRT(4, "framembs %d, mbaff %d, fieldpic %d\n",
			    p_sps->frm_mbs_only_flag,
			    p_sps->mb_adaptive_frame_field_flag,
			    p_slice_header->field_pic_flag);

		_set_dec_register(p_dec_cont->h264_regs, HWIF_PIC_TOPFIELD_E,
				  !p_slice_header->bottom_field_flag);

		_set_dec_register(p_dec_cont->h264_regs, HWIF_SEQ_MBAFF_E,
				  p_sps->mb_adaptive_frame_field_flag);

		_set_dec_register(p_dec_cont->h264_regs, HWIF_8X8TRANS_FLAG_E,
				  p_pps->transform8x8_flag);

		_set_dec_register(p_dec_cont->h264_regs, HWIF_BLACKWHITE_E,
				  p_sps->profile_idc >= 100 &&
				  p_sps->chroma_format_idc == 0);

		_set_dec_register(p_dec_cont->h264_regs, HWIF_TYPE1_QUANT_E,
				  p_pps->scaling_matrix_present_flag);
		if (p_pps->scaling_matrix_present_flag) {
			u32 j, tmp;
			u32 *p;

			u8 (*scaling_list)[64];

			p = (u32 *)((u8 *)p_dec_cont->asic_buff->
				     cabac_init.vir_addr +
				     ASIC_CABAC_INIT_BUFFER_SIZE +
				     ASIC_POC_BUFFER_SIZE);
			scaling_list =
			    p_dec_cont->storage.active_pps->scaling_list;
			for (i = 0; i < 6; i++) {
				for (j = 0; j < 4; j++) {
					tmp =
					    (scaling_list[i][4*j + 0] << 24) |
					    (scaling_list[i][4*j + 1] << 16) |
					    (scaling_list[i][4*j + 2] << 8) |
					    (scaling_list[i][4*j + 3]);
					*p++ = tmp;
				}
			}
			for (i = 6; i < 8; i++) {
				for (j = 0; j < 16; j++) {
					tmp =
					    (scaling_list[i][4*j + 0] << 24) |
					    (scaling_list[i][4*j + 1] << 16) |
					    (scaling_list[i][4*j + 2] << 8) |
					    (scaling_list[i][4*j + 3]);
					*p++ = tmp;
				}
			}
			vpu_mem_clean(&p_dec_cont->asic_buff->cabac_init);
		}
	}

/***************************************************************************/
skipped_high_profile:

	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUT_DIS, 0);

	/* _setup reference picture buffer */
	if (p_dec_cont->ref_buf_support) {
		struct storage_t *p_storage = &p_dec_cont->storage;
		u32 field_pic_flag;
		u32 mbaff;
		u32 pic_id0;
		u32 pic_id1;
		u32 flags = 0;
		enum refbu_mode_e refbu_mode;
		const struct pic_param_set_t *p_pps = p_storage->active_pps;
		/* TODO in this */
		field_pic_flag = p_slice_header->field_pic_flag;
		mbaff = p_storage->active_sps->mb_adaptive_frame_field_flag;
		refbu_mode = mbaff ? REFBU_MBAFF : REFBU_FRAME;
		refbu_mode = field_pic_flag ? REFBU_FIELD : refbu_mode;
		/*pic_id0 = p_dec_cont->storage.dpb[0].list[0];*/
		/*pic_id1 = p_dec_cont->storage.dpb[0].list[1];*/
		pic_id0 = p_storage->dpb[0].ref_list[0];
		pic_id1 = p_storage->dpb[0].ref_list[1];
		if (p_pps->num_ref_idx_l0_active > 1 ||
		    (IS_B_SLICE(p_storage->slice_header->slice_type) &&
		     p_pps->num_ref_idx_l0_active > 1))
			flags |= REFBU_MULTIPLE_REF_FRAMES;

		_refbu_setup(&p_dec_cont->ref_buffer_ctrl,
			     p_dec_cont->h264_regs,
			     refbu_mode,
			     IS_IDR_NAL_UNIT(p_storage->prev_nal_unit),
			     IS_B_SLICE(p_storage->slice_header->slice_type),
			     pic_id0,
			     pic_id1,
			     flags);
	}

	_set_dec_register(p_dec_cont->h264_regs, HWIF_CH_8PIX_ILEAV_E, 0);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_E, 1);
	VPU_DRV_DBG("before p_dec_cont->h264_regs[12]=0x%x\n",
		    p_dec_cont->h264_regs[12]);

	if (p_slice_header->field_pic_flag)
		p_dec_cont->h264hwdec_len[p_slice_header->bottom_field_flag] =
		    p_dec_cont->h264_regs[12];
	else
		p_dec_cont->h264hwdec_len[0] = p_dec_cont->h264_regs[12];
	if (p_slice_header->field_pic_flag)
		p_dec_cont->h264hwdec_len[p_slice_header->bottom_field_flag] =
		    p_dec_cont->h264_regs[12];
	else
		p_dec_cont->h264hwdec_len[0] = p_dec_cont->h264_regs[12];
	memcpy(h264regtmp, p_dec_cont->h264_regs,
	       DEC_X170_REGISTERS * sizeof(u32));

	for (run_hard_times = 0; run_hard_times < 3; run_hard_times++) {
		enum VPU_CMD_TYPE cmd;
		s32 len;

		H264_flush_regs(p_dec_cont);

		ret = vpu_client_wait_result(p_dec_cont->socket,
					     p_dec_cont->h264_regs,
					     DEC_X170_REGISTERS, &cmd,
					     &len);
		VPU_DRV_DBG("VPU_client_wait_result: ret %d, cmd %d, len %d\n",
			    ret, cmd, len);
		if (p_slice_header->field_pic_flag) {
			int idx = p_slice_header->bottom_field_flag;
			p_dec_cont->h264hwdec_len[idx] =
				p_dec_cont->h264_regs[12] -
				p_dec_cont->h264hwdec_len[idx];
			p_dec_cont->h264hw_status[idx] =
				p_dec_cont->h264_regs[1];
			p_dec_cont->h264hw_frame_len[idx] =
				p_dec_cont->hw_length;
		} else {
			p_dec_cont->h264hwdec_len[0] =
				p_dec_cont->h264_regs[12] -
				p_dec_cont->h264hwdec_len[0];
			p_dec_cont->h264hw_status[0] =
				p_dec_cont->h264_regs[1];
			p_dec_cont->h264hw_frame_len[0] =
				p_dec_cont->hw_length;
		}
		if ((VPU_SUCCESS != ret) || (cmd != VPU_SEND_CONFIG_ACK_OK)) {
			VPU_DRV_ERR("ret %d, cmd %08x\n", ret, cmd);
			return X170_DEC_SYSTEM_ERROR;
		}

		/*if(!p_dec_cont->ts_en)
			break;
		if((!(p_dec_cont->h264_regs[1]&0x1000)) && (i==0)) {
			u32 picwidth = p_sps->pic_width_in_mbs*16;
			u32 picheight = p_sps->pic_height_in_mbs*16;
			u32 j;
			if (dpb->current_out->data->mem.phy_addr !=
			    p_asic_buff->out_phy_addr)
				VPU_DRV_ERR("MEMORY IS ERROR!");

			if (p_slice_header->field_pic_flag) {
				u32 *p = (u32 *)(p_asic_buff->out_vir_addr +
				p_slice_header->bottom_field_flag *
					picwidth);
				for(j=0;j<picheight;j+=2)
					p[j*picwidth/4] = 0x66339988;
				vpu_mem_clean(&dpb->current_out->data->mem);
			} else {
				u32 *p = (u32 *)p_asic_buff->out_vir_addr;
				for(j=0;j<picheight;j++)
					p[j*picwidth/4] = 0x66339988;
				vpu_mem_clean(&dpb->current_out->data->mem);
			}
			memcpy(p_dec_cont->h264_regs,
			       h264regtmp, sizeof(h264regtmp));
		} else {
			break;
		} */

		p_seq_param_set = p_dec_cont->storage.active_sps;
		p_pic_param_set = p_dec_cont->storage.active_pps;

		if (p_seq_param_set == NULL || p_pic_param_set == NULL)
			break;
		if (p_pic_param_set->entropy_coding_mode_flag ||
		    p_dec_cont->storage.cavlc_fill_en ||
		    (p_seq_param_set->pic_width_in_mbs *
		     p_seq_param_set->pic_height_in_mbs <= 8192))
			break;

		/*if((p_dec_cont->h264_regs[1]==0x8100) &&
		  (run_hard_times==0))*/
		if (((p_dec_cont->h264_regs[1] == 0x4101) ||
		     (p_dec_cont->h264_regs[1] == 0x10100)) &&
		    (run_hard_times == 0)) {
			if (0 > process_cavlc_4k(p_dec_cont,
						 p_seq_param_set,
						 p_pic_param_set))
				break;
		} else if ((p_dec_cont->h264_regs[1] == 0x8100) &&
			   (run_hard_times == 1)) {
			memcpy(p_dec_cont->h264_regs, h264regtmp,
			       DEC_X170_REGISTERS * sizeof(u32));
		} else {
			break;
		}
	}

	VPU_DRV_DBG("p_dec_cont->h264_regs[1]=0x%x\n",
		    p_dec_cont->h264_regs[1]);
	VPU_DRV_DBG("p_dec_cont->h264_regs[12]=0x%x\n",
		    p_dec_cont->h264_regs[12]);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IRQ_STAT, 0);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IRQ, 0);

	/* _react to the HW return value */
	/*if decode success*/
/*    p_dispoutbuff->p_dispbuffer->_isdisplay = 1;*/

	asic_status =
	    _get_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IRQ_STAT);

	/* any B stuff detected by HW? (note reg name changed from
	 * b_detected to pic_inf) */
	if (_get_dec_register(p_dec_cont->h264_regs, HWIF_DEC_PIC_INF)) {
		ASSERT(p_dec_cont->h264_profile_support !=
		       H264_BASELINE_PROFILE);
		if ((p_dec_cont->h264_profile_support !=
		     H264_BASELINE_PROFILE) &&
		    (p_asic_buff->enable_dmv_and_poc == 0)) {
			VPU_DRV_PRT(4, "HW detected B slice ");
			VPU_DRV_PRT(4, "in baseline profile stream!!!\n");
			p_asic_buff->enable_dmv_and_poc = 1;
		}

		_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_PIC_INF, 0);
	}

	/* update reference buffer stat */
	if (asic_status & DEC_X170_IRQ_DEC_RDY) {
		u32 *p_mv = (u32 *)p_asic_buff->out_vir_addr;
		u32 tmp = dpb->dir_mv_offset;
		bool is_b_slice =
			IS_B_SLICE(p_dec_cont->storage.slice_header->
				slice_type);

		if (p_slice_header->field_pic_flag &&
		    p_slice_header->bottom_field_flag)
			tmp += dpb->pic_size_in_mbs * 32;

		p_mv = (u32 *)((u8 *)p_mv + tmp);

		if (p_dec_cont->ref_buf_support && !is_b_slice) {
			u32 is_intra_pic =
				IS_IDR_NAL_UNIT(p_dec_cont->
					storage.prev_nal_unit);
			_refbu_mv_statistics(&p_dec_cont->ref_buffer_ctrl,
					     p_dec_cont->h264_regs, p_mv,
					     p_asic_buff->enable_dmv_and_poc,
					     is_intra_pic);
		} else if (p_dec_cont->ref_buf_support) {
			_refbu_mv_statistics_b(&p_dec_cont->ref_buffer_ctrl,
					       p_dec_cont->h264_regs);
		}
	}

	{
		u32 last_read_address;
		u32 bytes_processed;
		const u32 start_address =
		    p_dec_cont->hw_stream_start_bus & (~DEC_X170_ALIGN_MASK);
		const u32 offset_bytes =
		    p_dec_cont->hw_stream_start_bus & DEC_X170_ALIGN_MASK;

		last_read_address =
		    _get_dec_register(p_dec_cont->h264_regs, HWIF_RLC_VLC_BASE);

		bytes_processed = last_read_address - start_address;

		VPU_DRV_PRT(4, "HW updated stream position: %08x\n"
			     "           processed bytes: %8d\n"
			     "     of which offset bytes: %8d\n",
			     last_read_address, bytes_processed, offset_bytes);

		if (!(asic_status & DEC_X170_IRQ_ASO)) {
			/* from start of the buffer add what HW has decoded */

			/* end - start smaller or equal than maximum */
			if ((bytes_processed - offset_bytes) >
			    p_dec_cont->hw_length) {
				if (!(asic_status &
				      DEC_X170_IRQ_STREAM_ERROR)) {
					VPU_DRV_ERR("new stream position");
					VPU_DRV_PRT(4, " out of range!\n");
					ASSERT(0);
				}

				/* consider all buffer processed */
				p_dec_cont->p_hw_stream_start +=
				    p_dec_cont->hw_length;
				p_dec_cont->hw_stream_start_bus +=
				    p_dec_cont->hw_length;
				p_dec_cont->hw_length = 0;/* no bytes left */
			} else {
				p_dec_cont->hw_length -=
				    (bytes_processed - offset_bytes);
				p_dec_cont->p_hw_stream_start +=
				    (bytes_processed - offset_bytes);
				p_dec_cont->hw_stream_start_bus +=
				    (bytes_processed - offset_bytes);
			}
			if (p_slice_header->field_pic_flag) {
				if (!
				    (p_dec_cont->h264hw_status
				     [p_slice_header->bottom_field_flag] &
				     0x1000))
					p_dec_cont->hw_length = 0;
			} else {
				if (!(p_dec_cont->h264hw_status[0] & 0x1000))
					p_dec_cont->hw_length = 0;
			}
		}
		/* else will continue decoding from the beginning of buffer */

		p_dec_cont->stream_pos_updated = 1;
	}

	return asic_status;
}

/*----------------------------------------------------------------------------
    _function name   : H264_flush_regs
    _description     :
    _return type     : void
    _argument        : struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
static void H264_flush_regs(struct dec_container_t *p_dec_cont)
{
	VPU_DRV_DBG("H264_flush_regs\n");

	if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE) {
		_set_dec_register(p_dec_cont->h264_regs, HWIF_QTABLE_BASE,
				  p_dec_cont->asic_buff->cabac_init.phy_addr);
	}
	p_dec_cont->h264_regs[57] |= 0xde;
	if (vpu_client_send_reg
	    (p_dec_cont->socket, p_dec_cont->h264_regs, DEC_X170_REGISTERS)) {
		VPU_DRV_DBG("H264_flush_regs fail\n");
	} else {
		VPU_DRV_DBG("H264_flush_regs success\n");
	}
}

/*----------------------------------------------------------------------------
    _function name : H264_setup_vlc_regs
    _description   : set up registers for vlc mode

    _return type   :
    _argument      : container
-----------------------------------------------------------------------------*/
void H264_setup_vlc_regs(struct dec_container_t *p_dec_cont)
{
	u32 tmp, i;
	u32 long_termflags = 0;
	u32 valid_flags = 0;
	u32 long_term_tmp = 0;
	s32 diff_poc, curr_poc, itmp;

	const struct seq_param_set_t *p_sps = p_dec_cont->storage.active_sps;
	const struct slice_header_t *p_slice_header =
		p_dec_cont->storage.slice_header;
	const struct pic_param_set_t *p_pps = p_dec_cont->storage.active_pps;
	const struct dpb_storage_t *p_dpb = p_dec_cont->storage.dpb;
	const struct storage_t *p_storage = &p_dec_cont->storage;

	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUT_DIS, 0);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_RLC_MODE_E, 0);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_INIT_QP,
			  p_pps->pic_init_qp);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_REFIDX0_ACTIVE,
			  p_pps->num_ref_idx_l0_active);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_REF_FRAMES,
			  p_sps->num_ref_frames);

	i = 0;
	while (p_sps->max_frame_num >> i)
		i++;
	_set_dec_register(p_dec_cont->h264_regs, HWIF_FRAMENUM_LEN, i - 1);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_FRAMENUM,
			  p_slice_header->frame_num);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_CONST_INTRA_E,
			  p_pps->constrained_intra_pred_flag);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_FILT_CTRL_PRES,
			  p_pps->deblocking_filter_control_present_flag);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_RDPIC_CNT_PRES,
			  p_pps->redundant_pic_cnt_present_flag);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_REFPIC_MK_LEN,
			  p_slice_header->dec_ref_pic_marking.strm_len);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_IDR_PIC_E,
			  IS_IDR_NAL_UNIT(p_storage->prev_nal_unit));
	_set_dec_register(p_dec_cont->h264_regs, HWIF_IDR_PIC_ID,
			  p_slice_header->idr_pic_id);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_PPS_ID,
			  p_storage->active_pps_id);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_POC_LENGTH,
			  p_slice_header->poc_length_hw);

	/* reference picture flags */

	/* TODO separate fields */
	if (p_slice_header->field_pic_flag) {
		ASSERT(p_dec_cont->h264_profile_support !=
		       H264_BASELINE_PROFILE);

		for (i = 0; i < 32; i++) {
			if (!p_dpb->buffer[i / 2]) {
				long_termflags <<= 1;
				valid_flags <<= 1;
			} else {
				long_term_tmp =
					p_dpb->buffer[i/2]->status[i&1] == 3;
				long_termflags =
					long_termflags << 1 | long_term_tmp;

				tmp = h264bsd_get_ref_pic_data_vlc_mode(p_dpb,
					i, 1) != NULL;
				valid_flags = valid_flags << 1 | tmp;
			}
		}
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFER_LTERM_E,
				  long_termflags);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFER_VALID_E,
				  valid_flags);
	} else {
		for (i = 0; i < 16; i++) {
			if (!p_dpb->buffer[i]) {
				long_termflags <<= 1;
				valid_flags <<= 1;
			} else {
				long_term_tmp = p_dpb->buffer[i]->status[0] ==
					LONG_TERM &&
					p_dpb->buffer[i]->status[1] ==
					LONG_TERM;
				long_termflags =
					long_termflags << 1 | long_term_tmp;

				tmp = h264bsd_get_ref_pic_data_vlc_mode(p_dpb,
					i, 0) != NULL;
				valid_flags = valid_flags << 1 | tmp;
			}
		}
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFER_LTERM_E,
				  long_termflags << 16);
		_set_dec_register(p_dec_cont->h264_regs, HWIF_REFER_VALID_E,
				  valid_flags << 16);
	}

	if (p_slice_header->field_pic_flag)
		curr_poc =
		    p_storage->poc->pic_order_cnt[p_slice_header->
						  bottom_field_flag];
	else
		curr_poc = MIN(p_storage->poc->pic_order_cnt[0],
			       p_storage->poc->pic_order_cnt[1]);

	for (i = 0; i < 16; i++) {
		if (p_dpb->buffer[i]) {
			u32 value = 0;
			if (p_dpb->buffer[i]->status[0] == 3 ||
			    p_dpb->buffer[i]->status[1] == 3) {
				_set_dec_register(p_dec_cont->h264_regs,
						  ref_pic_num[i],
						  p_dpb->buffer[i]->pic_num);
			} else {
				_set_dec_register(p_dec_cont->h264_regs,
						  ref_pic_num[i],
						  p_dpb->buffer[i]->frame_num);
			}
			diff_poc =
			    ABS(p_dpb->buffer[i]->pic_order_cnt[0] - curr_poc);
			itmp =
			    ABS(p_dpb->buffer[i]->pic_order_cnt[1] - curr_poc);
			value = (diff_poc < itmp ? 0x1 : 0) |
				(p_dpb->buffer[i]->is_field_pic ? 0x2 : 0);
			if (!vpu_mem_judge_iommu()) {
				p_dec_cont->asic_buff->ref_pic_list[i] |= value;
			} else {
				p_dec_cont->asic_buff->ref_pic_list[i] |=
				    (value << 10);
			}
		}
	}

	if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE) {
		if (p_dec_cont->asic_buff->enable_dmv_and_poc) {
			u32 *poc_base;
			u8 *vaddr = (u8 *)p_dec_cont->asic_buff
					->cabac_init.vir_addr;

			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_PICORD_COUNT_E, 1);
			poc_base =
				(u32 *)(vaddr + ASIC_CABAC_INIT_BUFFER_SIZE);
			for (i = 0; i < 32; i++) {
				if (p_dpb->buffer[i / 2]) {
					struct dpb_picture_t *buf =
						p_dpb->buffer[i/2];
					*poc_base++ = buf->pic_order_cnt[i&1];
				} else {
					*poc_base++ = 0;
				}
			}

			if (p_slice_header[0].field_pic_flag ||
			    !p_sps->mb_adaptive_frame_field_flag) {
				*poc_base++ = curr_poc;
			} else {
				*poc_base++ = p_storage->poc->pic_order_cnt[0];
				*poc_base++ = p_storage->poc->pic_order_cnt[1];
			}
		} else {
			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_PICORD_COUNT_E, 0);
		}

		_set_dec_register(p_dec_cont->h264_regs, HWIF_CABAC_E,
				  p_pps->entropy_coding_mode_flag);
		vpu_mem_clean(&p_dec_cont->asic_buff->cabac_init);
	}

	h264_stream_pos_update(p_dec_cont);
}

/*----------------------------------------------------------------------------
-    function name   : H264_init_ref_pic_list1
-    description     :
-    return type     : void
-    argument        : struct dec_container_t *p_dec_cont
-    argument        : u32 *list0
-    argument        : u32 *list1
-----------------------------------------------------------------------------*/
void H264_init_ref_pic_list1(struct dec_container_t *p_dec_cont, u32 *list0,
			     u32 *list1)
{
	u32 tmp, i;
	u32 idx, idx0, idx1, idx2;
	s32 ref_poc;
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_picture_t **pic;

	ref_poc =
	    MIN(p_storage->poc->pic_order_cnt[0],
		p_storage->poc->pic_order_cnt[1]);
	i = 0;

	pic = p_storage->dpb->buffer;
	while (pic[list0[i]] && IS_SHORT_TERM_FRAME(pic[list0[i]]) &&
	       MIN(pic[list0[i]]->pic_order_cnt[0],
		   pic[list0[i]]->pic_order_cnt[1]) < ref_poc)
		i++;

	idx0 = i;

	while (pic[list0[i]] && IS_SHORT_TERM_FRAME(pic[list0[i]]))
		i++;

	idx1 = i;

	while (pic[list0[i]] && IS_LONG_TERM_FRAME(pic[list0[i]]))
		i++;

	idx2 = i;

	/* list L1 */
	for (i = idx0, idx = 0; i < idx1; i++, idx++)
		list1[idx] = list0[i];

	for (i = 0; i < idx0; i++, idx++)
		list1[idx] = list0[i];

	for (i = idx1; idx < 16; idx++, i++)
		list1[idx] = list0[i];

	if (idx2 > 1) {
		tmp = 0;
		for (i = 0; i < idx2; i++)
			tmp += (list0[i] != list1[i]) ? 1 : 0;
		/* lists are equal -> switch list1[0] and list1[1] */
		if (!tmp) {
			i = list1[0];
			list1[0] = list1[1];
			list1[1] = i;
		}
	}
}

/*----------------------------------------------------------------------------
-   function name   : H264_init_ref_pic_list1F
-   description     :
-   return type     : void
-   argument        : struct dec_container_t *p_dec_cont
-   argument        : u32 *list0
-   argument        : u32 *list1
-----------------------------------------------------------------------------*/
void H264_init_ref_pic_list1F(struct dec_container_t *p_dec_cont, u32 *list0,
			      u32 *list1)
{
	u32 i;
	u32 idx, idx0, idx1;
	s32 ref_poc;
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_picture_t **pic;

	ref_poc =
	    p_storage->poc->pic_order_cnt[p_storage->
					  slice_header[0].bottom_field_flag];
	i = 0;

	pic = p_storage->dpb->buffer;
	while (pic[list0[i]] && IS_SHORT_TERM_FRAME_F(pic[list0[i]]) &&
	       FIELD_POC(pic[list0[i]]) <= ref_poc)
		i++;

	idx0 = i;

	while (pic[list0[i]] && IS_SHORT_TERM_FRAME_F(pic[list0[i]]))
		i++;

	idx1 = i;

	/* list L1 */
	for (i = idx0, idx = 0; i < idx1; i++, idx++)
		list1[idx] = list0[i];

	for (i = 0; i < idx0; i++, idx++)
		list1[idx] = list0[i];

	for (i = idx1; idx < 16; idx++, i++)
		list1[idx] = list0[i];
}

/*----------------------------------------------------------------------------
    _function name   : H264_init_ref_pic_list
    _description     :
    _return type     : void
    _argument        : struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
void H264_init_ref_pic_list(struct dec_container_t *p_dec_cont)
{
	struct slice_header_t *p_slice_header =
		p_dec_cont->storage.slice_header;
	struct poc_storage_t *poc = p_dec_cont->storage.poc;
	struct dpb_storage_t *dpb = p_dec_cont->storage.dpb;
	u32 i;
	u32 list0[34] = {
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
		18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33
	};
	u32 list1[34] = {
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
		18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33
	};
	u32 list_p[34] = {
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
		18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33
	};

	/* B lists */
	if (p_slice_header->field_pic_flag) {
		/* list 0 */
		_shell_sort_f(dpb, list0, 1,
			      poc->pic_order_cnt[p_slice_header->
						bottom_field_flag]);
		if (p_dec_cont->storage.view &&
		    p_dec_cont->storage.inter_view_ref) {
			i = 0;
			while (IS_REF_FRAME_F(dpb->buffer[list0[i]]))
				i++;
			list0[i] = 15;
		}
		/* list 1 */
		H264_init_ref_pic_list1F(p_dec_cont, list0, list1);
		for (i = 0; i < 16; i++) {
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list0[i], list0[i]);
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list1[i], list1[i]);
		}
	} else {
		/* list 0 */
		_shell_sort(dpb, list0, 1,
			    MIN(poc->pic_order_cnt[0], poc->pic_order_cnt[1]));
		if (p_dec_cont->storage.view &&
		    p_dec_cont->storage.inter_view_ref) {
			i = 0;
			while (IS_REF_FRAME(dpb->buffer[list0[i]]))
				i++;
			list0[i] = 15;
		}
		/* list 1 */
		H264_init_ref_pic_list1(p_dec_cont, list0, list1);
		for (i = 0; i < 16; i++) {
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list0[i], list0[i]);
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list1[i], list1[i]);
		}
	}

	/* P list */
	if (p_slice_header->field_pic_flag) {
		_shell_sort_f(dpb, list_p, 0, 0);
		if (p_dec_cont->storage.view &&
		    p_dec_cont->storage.inter_view_ref) {
			i = 0;
			while (IS_REF_FRAME_F(dpb->buffer[list_p[i]]))
				i++;
			list_p[i] = 15;
		}
		for (i = 0; i < 16; i++) {
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list_p[i], list_p[i]);

			/* copy to dpb for error handling purposes */
			/*dpb[0].list[i] = listP[i];*/
			/*dpb[1].list[i] = listP[i];*/
			if (i < 2) {
				dpb[0].ref_list[i] = list_p[i];
				dpb[1].ref_list[i] = list_p[i];
			}
		}
	} else {
		_shell_sort(dpb, list_p, 0, 0);
		if (p_dec_cont->storage.view &&
		    p_dec_cont->storage.inter_view_ref) {
			i = 0;
			while (IS_REF_FRAME(dpb->buffer[list_p[i]]))
				i++;
			list_p[i] = 15;
		}
		for (i = 0; i < 16; i++) {
			_set_dec_register(p_dec_cont->h264_regs,
					  ref_pic_list_p[i], list_p[i]);
			/* copy to dpb for error handling purposes */
			/*dpb[0].list[i] = listP[i];*/
			/*dpb[1].list[i] = listP[i];*/
			if (i < 2) {
				dpb[0].ref_list[i] = list_p[i];
				dpb[1].ref_list[i] = list_p[i];
			}
		}
	}
}

/*----------------------------------------------------------------------------
-    function name : h264_stream_pos_update
-    description   : set stream phy_base and length related registers
-
-    return type   :
-    argument      : container
-----------------------------------------------------------------------------*/
void h264_stream_pos_update(struct dec_container_t *p_dec_cont)
{
	u32 tmp;

	VPU_DRV_PRT(4, "h264_stream_pos_update:\n");
	tmp = 0;

	/* NAL start prefix in stream start is 0 0 0 or 0 0 1 */
	if (!(*p_dec_cont->p_hw_stream_start +
	     *(p_dec_cont->p_hw_stream_start + 1))) {
		if (*(p_dec_cont->p_hw_stream_start + 2) < 2)
			tmp = 1;
	}

	VPU_DRV_PRT(4, "\t_byte stream   %8d\n", tmp);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_START_CODE_E, tmp);

	/* bit offset if phy_base is unaligned */
	tmp = (p_dec_cont->hw_stream_start_offset & DEC_X170_ALIGN_MASK) * 8;

	VPU_DRV_PRT(4, "\t_start bit pos %8d\n", tmp);

	_set_dec_register(p_dec_cont->h264_regs, HWIF_STRM_START_BIT, tmp);

	p_dec_cont->hw_bit_pos = tmp;

	/* invalidate operate when iommu enable.*/
	if (!vpu_mem_judge_iommu()) {
		/* unaligned phy_base */
		tmp = p_dec_cont->hw_stream_start_bus +
			p_dec_cont->hw_stream_start_offset;
	} else {
		if (p_dec_cont->hw_stream_start_bus >= 1024 ||
		    p_dec_cont->hw_stream_start_offset >= 0x400000) {
			VPU_DRV_ERR("enable iommu, fatal error!!!\n");
			return;
		}
		/* unaligned phy_base */
		tmp = p_dec_cont->hw_stream_start_bus |
			(p_dec_cont->hw_stream_start_offset << 10);
	}
	VPU_DRV_PRT(4, "\t_stream phy_base   %08x\n", tmp);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_RLC_VLC_BASE, tmp);

	tmp = p_dec_cont->hw_length;	/* unaligned stream */
	tmp += p_dec_cont->hw_bit_pos / 8;	/* add the alignmet bytes */

	VPU_DRV_PRT(4, "\t_stream length %8d\n", tmp);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_STREAM_LEN, tmp);
}

/*----------------------------------------------------------------------------
_   function name : H264_prepare_cabac_init_tables
_   description   : _prepare CABAC initialization tables
_
_   return type   : void
_   argument      : _dec_asic_buffers_t *p_asic_buff
-----------------------------------------------------------------------------*/
void H264_prepare_cabac_init_tables(struct _dec_asic_buffers_t *p_asic_buff)
{
	struct vpumem_linear *cabac_init = &p_asic_buff->cabac_init;
	ASSERT(cabac_init->vir_addr != NULL);
	memcpy(cabac_init->vir_addr, cabac_init_values, 4 * 460 * 2);
	vpu_mem_clean(cabac_init);
}

void _dispbuff_malloc(u32 width, u32 height)
{
	u32 i, size;
	/*vpu_mem_linear_t info;*/

	/*for(i=0; i<3; i++) {
		size = width*height*3/2;
		memset(&info, 0, sizeof(info));
		vpu_malloc_linear(&info,size);
		_display_buff[i].size = info.size;
		_display_buff[i].vir_addr = info.vir_addr;
		_display_buff[i].phy_addr = info.phy_addr;
		_display_buff[i].width = width;
		_display_buff[i].height = height;
		_display_buff[i]._isdisplay = 0;
	} */

	size = width * height * 3 / 2;
	memset(&_display_buff, 0, sizeof(_display_buff));
	i = vpu_malloc_linear(&_display_buff, size);
	if (i)
		VPU_DRV_ERR("vpu_malloc_linear fail\n");
}

void _dispbuff_free(void)
{
	/*u32 i; */
	/*struct vpumem_linear info; */

	/*for(i=0;i<3;i++)
	   {
	   info.vir_addr = _display_buff[i].vir_addr;
	   info.phy_addr = _display_buff[i].phy_addr;
	   info.size = _display_buff[i].size ;
	   VPU_free_linear(&info);
	   _display_buff[i]._isdisplay = 0;
	   } */
	vpu_free_linear(&_display_buff);
}

struct _disp_linear_mem *_get_dispbuff(void)
{
	return NULL;		/*&_display_buff;*/
}

#if PIPELINE_CONFIG_ENABLE
static void pipelineconfig(u32 *h264_regs, u32 memorydispaddr, u32 inwidth,
		    u32 inheight, u32 outwidth, u32 outheight,
		    enum pp_out_format mode)
{
	u32 *pp_regs = h264_regs + 60;	/*DEC_X170_REGISTERS;*/

	memset(pp_regs, 0, 41 * 4);

	switch (inwidth) {
	case 160:
		inheight = 120;
		outwidth = 480;
		outheight = 360;
		break;

	case 320:
		break;

	case 640:
		return;

	default:
		return;
	}

	switch (mode) {
	case SCALE_PP:
		if (outwidth > inwidth) {
			_set_dec_register(h264_regs, HWIF_HOR_SCALE_MODE, 1);

			_set_dec_register(h264_regs, HWIF_SCALE_WRATIO,
					  ((outwidth - 1) * 65536) / (inwidth -
								      1));

			_set_dec_register(h264_regs, HWIF_WSCALE_INVRA,
					  ((inwidth - 1) * 65536) / (outwidth -
								     1));
		} else {
			_set_dec_register(h264_regs, HWIF_HOR_SCALE_MODE, 2);

			_set_dec_register(h264_regs, HWIF_WSCALE_INVRA,
					  ((outwidth) * 65536) / inwidth);
		}

		if (outheight > inheight) {
			_set_dec_register(h264_regs, HWIF_VER_SCALE_MODE, 1);

			_set_dec_register(h264_regs, HWIF_SCALE_HRATIO,
					  ((outheight -
					    1) * 65536) / (inheight - 1));

			_set_dec_register(h264_regs, HWIF_HSCALE_INVRA,
					  ((inheight -
					    1) * 65536) / (outheight - 1));
		} else {
			_set_dec_register(h264_regs, HWIF_VER_SCALE_MODE, 2);

			_set_dec_register(h264_regs, HWIF_HSCALE_INVRA,
					  ((outheight) * 65536 /
					   inheight + 1));
		}

		h264_regs[60] = 0x2;
		h264_regs[61] = 0xffff05f0;
		h264_regs[62] = 0;
		h264_regs[63] = h264_regs[13];
		h264_regs[64] =
		    (h264_regs[13] + inwidth * ((inheight + 15) & (~0xf)));
		h264_regs[65] = 0;
		h264_regs[66] = memorydispaddr;
		h264_regs[67] =
		    (memorydispaddr + outwidth * ((outheight + 15) & (~0xf)));
		h264_regs[68] = 0;
		h264_regs[69] = 0;
		h264_regs[70] = 0;
		h264_regs[71] = 0;
		h264_regs[72] = (inwidth >> 4) | ((inheight >> 4) << 9);
		/*0x8878;*/
		h264_regs[73] = 0;
		h264_regs[74] = 0;
/*            h264_regs[79] += 0x20000000;*/
/*            h264_regs[80] = 0x05000000;*/

		h264_regs[82] = 0;
		h264_regs[83] = 0;
		h264_regs[84] = 0;

		h264_regs[85] = 0x34000000 + (outwidth << 4) +
			(outheight << 15) + ((inheight >> 3) & 1) +
			((inwidth >> 2) & 2);
		/*0x34f03200;*/
		h264_regs[86] = 0;
		h264_regs[87] = 0;

		h264_regs[88] = (inwidth >> 4) << 23;	/*0x3c000000;*/
		h264_regs[89] = 0;
		h264_regs[90] = 0;
		h264_regs[91] = 0;

		h264_regs[92] = outwidth;	/*0x320;*/
		h264_regs[93] = 0;
		h264_regs[94] = 0;

		break;

	default:
		VPU_DRV_PRT(4, "PP mode not use! haha!");
		break;
	}
}
#endif
