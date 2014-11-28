/*
 * Rockchip RK3288 VPU codec decoder driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "rk3288_vdpu_hw.h"
#include "vpu/rk_vdpu_regs.h"

#define SHOW_SORT_PROC				0
#define SHOW_LIST_INFO				0

#define REG_NUM_9190_DEC                        (60)
#define REG_NUM_9190_PP                         (41)
#define REG_NUM_9190_DEC_PP                     (REG_NUM_9190_DEC \
                                                +REG_NUM_9190_PP)

#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))
#define DEC_8190_ALIGN_MASK         0x07U

struct rk3288_vpu_reg {
	const char* name;
	const u32 base;
	const u32 mask;
	const u32 lsb;
};

static u32 _check_status_eq(struct rk3288_vpu_h264_dpb_entry *p,
			enum DPB_PIC_TYPE type, enum DPB_PIC_STATUS status)
{
	u32 ret = 0;
	switch (type) {
	case PIC_TOP : {
		ret = (p->status[0] == status);
	} break;
	case PIC_BOT : {
		ret = (p->status[1] == status);
	} break;
	case PIC_FRAME : {
		ret = ((p->status[0] == status) && (p->status[1] == status));
	} break;
	default : {
	} break;
	}
	return ret;
}

static u32 _check_status_ne(struct rk3288_vpu_h264_dpb_entry *p,
			enum DPB_PIC_TYPE type, enum DPB_PIC_STATUS status)
{
	u32 ret = 0;
	switch (type) {
	case PIC_TOP : {
		ret = (p->status[0] != status);
	} break;
	case PIC_BOT : {
		ret = (p->status[1] != status);
	} break;
	case PIC_FRAME : {
		ret = ((p->status[0] != status) && (p->status[1] != status));
	} break;
	default : {
	} break;
	}
	return ret;
}

#define PIC_IS_VALID(p, type)	_check_status_ne((p), \
				(enum DPB_PIC_TYPE)(type), PIC_EMPTY)
#define PIC_IS_EXIST(p, type)	(_check_status_ne((p), \
				(enum DPB_PIC_TYPE)(type), PIC_EMPTY) && \
				 _check_status_ne((p), \
				(enum DPB_PIC_TYPE)(type), PIC_NON_EXISTING))
#define PIC_IS_REF(p, type)	(_check_status_eq((p), \
				(enum DPB_PIC_TYPE)(type), PIC_SHORT_TERM) || \
				 _check_status_eq((p), \
				(enum DPB_PIC_TYPE)(type), PIC_LONG_TERM))
#define PIC_IS_ST_TERM(p, type) _check_status_eq((p), \
				(enum DPB_PIC_TYPE)(type), PIC_SHORT_TERM)
#define PIC_IS_LT_TERM(p, type) _check_status_eq((p), \
				(enum DPB_PIC_TYPE)(type), PIC_LONG_TERM)

static s32 h264_get_poc(struct rk3288_vpu_h264_dpb_entry *p,
			enum DPB_PIC_TYPE type)
{
	s32 poc = 0;
	switch (type) {
	case PIC_TOP : {
		poc = p->top_field_order_cnt;
	} break;
	case PIC_BOT : {
		poc = p->bottom_field_order_cnt;
	} break;
	case PIC_FRAME : {
		poc = p->top_field_order_cnt < p->bottom_field_order_cnt ?
		      p->top_field_order_cnt : p->bottom_field_order_cnt;
	} break;
	default : {
	} break;
	}
	return poc;
}

static const u32 h264_cabac_table[4*460*2/4] =
{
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

const enum HWIF_VDPU_E regs_list0[16] = {
	HWIF_BINIT_RLIST_F0, HWIF_BINIT_RLIST_F1, HWIF_BINIT_RLIST_F2,
	HWIF_BINIT_RLIST_F3, HWIF_BINIT_RLIST_F4, HWIF_BINIT_RLIST_F5,
	HWIF_BINIT_RLIST_F6, HWIF_BINIT_RLIST_F7, HWIF_BINIT_RLIST_F8,
	HWIF_BINIT_RLIST_F9, HWIF_BINIT_RLIST_F10, HWIF_BINIT_RLIST_F11,
	HWIF_BINIT_RLIST_F12, HWIF_BINIT_RLIST_F13, HWIF_BINIT_RLIST_F14,
	HWIF_BINIT_RLIST_F15
};

const enum HWIF_VDPU_E regs_list1[16] = {
	HWIF_BINIT_RLIST_B0, HWIF_BINIT_RLIST_B1, HWIF_BINIT_RLIST_B2,
	HWIF_BINIT_RLIST_B3, HWIF_BINIT_RLIST_B4, HWIF_BINIT_RLIST_B5,
	HWIF_BINIT_RLIST_B6, HWIF_BINIT_RLIST_B7, HWIF_BINIT_RLIST_B8,
	HWIF_BINIT_RLIST_B9, HWIF_BINIT_RLIST_B10, HWIF_BINIT_RLIST_B11,
	HWIF_BINIT_RLIST_B12, HWIF_BINIT_RLIST_B13, HWIF_BINIT_RLIST_B14,
	HWIF_BINIT_RLIST_B15
};

const enum HWIF_VDPU_E regs_listP[16] = {
	HWIF_PINIT_RLIST_F0, HWIF_PINIT_RLIST_F1, HWIF_PINIT_RLIST_F2,
	HWIF_PINIT_RLIST_F3, HWIF_PINIT_RLIST_F4, HWIF_PINIT_RLIST_F5,
	HWIF_PINIT_RLIST_F6, HWIF_PINIT_RLIST_F7, HWIF_PINIT_RLIST_F8,
	HWIF_PINIT_RLIST_F9, HWIF_PINIT_RLIST_F10, HWIF_PINIT_RLIST_F11,
	HWIF_PINIT_RLIST_F12, HWIF_PINIT_RLIST_F13, HWIF_PINIT_RLIST_F14,
	HWIF_PINIT_RLIST_F15
};


static void h264_frame_list_init(struct rk_vdpu_regs *reg,
				struct rk3288_vpu_h264_dpb_entry *pics,
				s32 curr_poc)
{
	/* list index to dpb index map */
	u32 dpb_idx = 0, i, pic_vld_num = 0;
	u32 pic_st[16], pic_st_num = 0;
	u32 pic_lt[16], pic_lt_num = 0;
	u32 list0[16], list1[16], listP[16];
	u32 st_neg_num = 0;
	u32 st_pos_num = 0;

	/* init status */
	for (i = 0; i < 16; i++) {
		pic_st[i] = pic_lt[i] = i;
		list0[i]  = list1[i]  = listP[i] = i;
	}

	/* get total valid frames */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_VALID(&pics[dpb_idx], PIC_FRAME)) {
			pic_vld_num++;
		}
	}

	/* get all short term reference frames */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_ST_TERM(&pics[dpb_idx], PIC_FRAME)) {
#if SHOW_SORT_PROC
			pr_info("st list idx %2d: %2d", pic_st_num, dpb_idx);
#endif
			pic_st[pic_st_num]	= dpb_idx;
			pic_st_num++;
		}
	}

	/* get all long term reference frame */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_LT_TERM(&pics[dpb_idx], PIC_FRAME)) {
#if SHOW_SORT_PROC
			pr_info("lt list idx %2d: %2d", pic_st_num, dpb_idx);
#endif
			pic_lt[pic_lt_num] = dpb_idx;
			pic_lt_num++;
		}
	}

	for (i = 0; i < pic_st_num; i++) {
		s32 ref_poc = h264_get_poc(&pics[pic_st[i]], PIC_FRAME);
		if (ref_poc < curr_poc) {
			st_neg_num++;
		}
	}
	st_pos_num = pic_st_num - st_neg_num;

	/*
	 * check list0 and list1 identical.
	 * NOTE: in frame case list0 size equal to list1 size
	 * but in field case it is not.
	 */
	if (pic_st_num + pic_lt_num > 1) {
		u32 diff = 0;
		for (i = 0; i < pic_st_num + pic_lt_num; i++) {
			if (list0[i] != list1[i]) {
				diff = 1;
				break;
			}
		}

		if (!diff) {
			/* if list0 and list1 are the same
			   swap list1[0] and list1[1] */
			u32 tmp = list1[0];
			list1[0] = list1[1];
			list1[1] = tmp;
		}
	}

	/* write to hw regs */
	for (i = 0; i < 16; i++) {
		rk_vdpu_regs_write(reg, regs_listP[i], listP[i]);
		rk_vdpu_regs_write(reg, regs_list0[i], list0[i]);
		rk_vdpu_regs_write(reg, regs_list1[i], list1[i]);
	}

#if SHOW_LIST_INFO
	pr_info("regs list info:");
	pr_info("list0: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		list0[0], list0[1], list0[ 2], list0[ 3], list0[ 4], list0[ 5], list0[ 6], list0[ 7],
		list0[8], list0[9], list0[10], list0[11], list0[12], list0[13], list0[14], list0[15]);
	pr_info("list1: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		list1[0], list1[1], list1[ 2], list1[ 3], list1[ 4], list1[ 5], list1[ 6], list1[ 7],
		list1[8], list1[9], list1[10], list1[11], list1[12], list1[13], list1[14], list1[15]);
	pr_info("listP: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		listP[0], listP[1], listP[ 2], listP[ 3], listP[ 4], listP[ 5], listP[ 6], listP[ 7],
		listP[8], listP[9], listP[10], listP[11], listP[12], listP[13], listP[14], listP[15]);
#endif
}

static void h264_field_list_init(struct rk_vdpu_regs *reg,
				 struct rk3288_vpu_h264_dpb_entry *pics,
				 s32 curr_poc)
{
	/* list index to dpb index map */
	u32 dpb_idx = 0, i, pic_vld_num = 0;
	u32 pic_st[16], pic_st_num = 0, st_neg_num = 0, st_pos_num = 0;
	u32 pic_lt[16], pic_lt_num = 0;
	u32 list0[16], list1[16], listP[16];
	s32 ref_poc;

	/* init status */
	for (i = 0; i < 16; i++) {
		pic_st[i] = pic_lt[i] = i;
		list0[i]  = list1[i]  = listP[i] = i;
	}

	/* get total valid frames */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_VALID(&pics[dpb_idx], PIC_FRAME)) {
			pic_vld_num++;
		}
	}

	/* get all short term reference frames */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_ST_TERM(&pics[dpb_idx], PIC_FRAME)) {
#if SHOW_SORT_PROC
			pr_info("st list idx %2d: %2d", pic_st_num, dpb_idx);
#endif
			pic_st[pic_st_num]	= dpb_idx;
			pic_st_num++;

			ref_poc = h264_get_poc(&pics[pic_st[i]], PIC_FRAME);
			if (ref_poc < curr_poc) {
				st_neg_num++;
			} else {
				st_pos_num++;
			}
		}
	}

	/* get all long term reference frame */
	for (dpb_idx = 0; dpb_idx < 16; dpb_idx++) {
		if (PIC_IS_LT_TERM(&pics[dpb_idx], PIC_FRAME)) {
#if SHOW_SORT_PROC
			pr_info("lt list idx %2d: %2d", pic_st_num, dpb_idx);
#endif
			pic_lt[pic_lt_num] = dpb_idx;
			pic_lt_num++;
		}
	}

	/*
	 * check list0 and list1 identical.
	 * NOTE: in frame case list0 size equal to list1 size
	 * but in field case it is not.
	 */
	if (pic_st_num + pic_lt_num > 1) {
		u32 diff = 0;
		for (i = 0; i < pic_st_num + pic_lt_num; i++) {
			if (list0[i] != list1[i]) {
				diff = 1;
				break;
			}
		}

		if (!diff) {
			/*
			 * if list0 and list1 are the same
			 * swap list1[0] and list1[1]
			 */
			u32 tmp = list1[0];
			list1[0] = list1[1];
			list1[1] = tmp;
		}
	}

	/* write to hw regs */
	for (i = 0; i < 16; i++) {
		rk_vdpu_regs_write(reg, regs_listP[i], listP[i]);
		rk_vdpu_regs_write(reg, regs_list0[i], list0[i]);
		rk_vdpu_regs_write(reg, regs_list1[i], list1[i]);
	}

#if SHOW_LIST_INFO
	pr_info("regs list info:");
	pr_info("list0: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		list0[0], list0[1], list0[ 2], list0[ 3], list0[ 4], list0[ 5], list0[ 6], list0[ 7],
		list0[8], list0[9], list0[10], list0[11], list0[12], list0[13], list0[14], list0[15]);
	pr_info("list1: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		list1[0], list1[1], list1[ 2], list1[ 3], list1[ 4], list1[ 5], list1[ 6], list1[ 7],
		list1[8], list1[9], list1[10], list1[11], list1[12], list1[13], list1[14], list1[15]);
	pr_info("listP: %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d %.2d",
		listP[0], listP[1], listP[ 2], listP[ 3], listP[ 4], listP[ 5], listP[ 6], listP[ 7],
		listP[8], listP[9], listP[10], listP[11], listP[12], listP[13], listP[14], listP[15]);
#endif
}

const enum HWIF_VDPU_E regs_ref_base[16] = {
	HWIF_REFER0_BASE, HWIF_REFER1_BASE, HWIF_REFER2_BASE,
	HWIF_REFER3_BASE, HWIF_REFER4_BASE, HWIF_REFER5_BASE,
	HWIF_REFER6_BASE, HWIF_REFER7_BASE, HWIF_REFER8_BASE,
	HWIF_REFER9_BASE, HWIF_REFER10_BASE, HWIF_REFER11_BASE,
	HWIF_REFER12_BASE, HWIF_REFER13_BASE, HWIF_REFER14_BASE,
	HWIF_REFER15_BASE
};

const enum HWIF_VDPU_E regs_pic_num[16] = {
	HWIF_REFER0_NBR, HWIF_REFER1_NBR, HWIF_REFER2_NBR,
	HWIF_REFER3_NBR, HWIF_REFER4_NBR, HWIF_REFER5_NBR,
	HWIF_REFER6_NBR, HWIF_REFER7_NBR, HWIF_REFER8_NBR,
	HWIF_REFER9_NBR, HWIF_REFER10_NBR, HWIF_REFER11_NBR,
	HWIF_REFER12_NBR, HWIF_REFER13_NBR, HWIF_REFER14_NBR,
	HWIF_REFER15_NBR
};


/* check for start code is 000 or 001 */
static uint32_t check_start_code(u8 *str)
{
	if ((str[0] + str[1]) == 0 && str[2] < 2) {
		return 1;
	} else {
		return 0;
	}
}

struct rk3288_vpu_h264_dec_ext_run_data {
	/* private buffer for tables. buffer contains:
	   CABAC table        size 3680               fix value
	   scaling list table size 6*16+2*64 = 224    changes from frame to frame
	   poc table          size 34*4 = 136         changes from frame to
	   total 4040 bytes */
	/* FIXME: hardcode to max size of 264 and vp8 first */
	/* this need virtual address of this table to fill data */
	dma_addr priv_buf; /* rk3288_vpu_264_dec_priv_tbl */
	size_t priv_size; /* TODO: need to query this, not hardcode size */
	
	/* FIXME: caller should provide the register file buffer otherwise api
	   function need to allocate the register buffer on stack */
	u32 *reg_buf;
	size_t reg_buf_size;
};

static u32* h264_dec_get_reg_buf(struct rk3288_vpu_hw_work *hw_work)
{
	return ((struct rk3288_vpu_h264_dec_ext_run_data*)hw_work->ext_run_data)->reg_buf;
}

static size_t h264_dec_get_reg_buf_size(struct rk3288_vpu_hw_work *hw_work)
{
	return ((struct rk3288_vpu_h264_dec_ext_run_data*)hw_work->ext_run_data)->reg_buf_size;
}

static void h264_dec_free_ext_work_data(struct rk3288_vpu_ctx *ctx, void *data);

static int h264_dec_malloc_ext_work_data(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_hw_work *hw_work)
{
	u32 *reg_file = NULL;
	struct rk3288_vpu_h264_dec_ext_run_data *ext_run_data = kzalloc(REG_NUM_9190_DEC_PP * sizeof(u32), GFP_KERNEL);
	if(NULL == ext_run_data){
		vpu_err("allocate h264D ext_run_data failed\n");
		return -ENOMEM;
	}
	reg_file = kzalloc(REG_NUM_9190_DEC_PP * sizeof(u32), GFP_KERNEL);
	if(NULL == reg_file) {
		vpu_err("allocate h264D reg_file failed\n");
		kfree(ext_run_data);
		return -ENOMEM;
	}
	
	/* malloc priv_buf ourself */
	if (dma_alloc(ctx->dev, sizeof(struct rk3288_vpu_264_dec_priv_tbl), &ext_run_data->priv_buf) != 0) {
		vpu_err("allocate h264 priv_buf failed\n");
		kfree(ext_run_data);
		kfree(reg_file);
		return -ENOMEM;
	}
	ext_run_data->priv_size = sizeof(struct rk3288_vpu_264_dec_priv_tbl);/* the value will be changed */
	ext_run_data->reg_buf = reg_file;
	ext_run_data->reg_buf_size = REG_NUM_9190_DEC_PP * sizeof(u32);
	hw_work->ext_run_data = (void*)ext_run_data;
	hw_work->ext_free_func = h264_dec_free_ext_work_data;
	hw_work->get_reg_buf_func = h264_dec_get_reg_buf;
	hw_work->get_reg_buf_size_func = h264_dec_get_reg_buf_size;
	return 0;
}

static void h264_dec_free_ext_work_data(struct rk3288_vpu_ctx *ctx, void *data)
{
	struct rk3288_vpu_h264_dec_ext_run_data *ext_run_data = (struct rk3288_vpu_h264_dec_ext_run_data *)data;
	dma_free(ctx->dev, sizeof(struct rk3288_vpu_264_dec_priv_tbl), &ext_run_data->priv_buf);
	kfree(ext_run_data->reg_buf);
	kfree(data);
}

/* malloc the hw_work memory */
static int malloc_work_data(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_hw_work **pp_hw_work,
		Malloc_ext_run_data_func malloc_func)
{
	struct rk3288_vpu_hw_work *hw_work = kzalloc(sizeof(struct rk3288_vpu_hw_work), GFP_KERNEL);
	if(NULL == hw_work) {
		vpu_err("allocate hw_work failed\n");
		return -ENOMEM;
	}
	if(NULL != malloc_func){
		hw_work->ext_malloc_func = malloc_func;
		if(0 != malloc_func(ctx, hw_work)){
			kfree(hw_work);
			vpu_err("allocate extra data failed\n");
			return -ENOMEM;
		}
	}
	hw_work->ctx = ctx;
	*pp_hw_work = hw_work;
	return 0;
}

/* free the hw_work memory */
static void free_work_data(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_hw_work *hw_work)
{
	if(hw_work->ext_free_func) {
		hw_work->ext_free_func(ctx, hw_work->ext_run_data);
		hw_work->ext_run_data = NULL;
	}
	kfree(hw_work);
}

void rk3288_vpu_h264_dec_run(struct rk3288_vpu_ctx *ctx,
		struct rk3288_vpu_h264_dec_run_data *data)
{
	u32 need_mvs	= 0;
	u32 mono_chrome	= 0;
	u32 lt_flags	= 0;
	u32 vld_flags	= 0;
	u32 i;
	struct rk3288_vpu_hw_work *hw_work = NULL;
	uint32_t have_start_code;
	struct v4l2_ctrl_h264_sps *sps = data->sps;
	struct v4l2_ctrl_h264_pps *pps = data->pps;
	struct v4l2_ctrl_h264_slice_param *slice = data->slice_param;
	struct rk3288_vpu_h264_dec_param *dec_param = data->dec_param;
	struct rk3288_vpu_h264_dpb_entry *pics = dec_param->dpb;

	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	/* u32 reg_file[REG_NUM_9190_DEC_PP]; */
	u32 *reg_file = NULL;
	
	if(malloc_work_data(ctx, &hw_work, h264_dec_malloc_ext_work_data) != 0) {
		rk3288_vpu_h264_dec_run_done(ctx, data, -ENOMEM);
		return;
	}
	reg_file = h264_dec_get_reg_buf(hw_work);
	
	regs->regs_base = reg_file;
	regs->regs_size = REG_NUM_9190_DEC_PP;
	regs->regs_log  = 0;

	rk_vdpu_regs_set_log(regs, 1);

	/* hardware basic info init */
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_ENDIAN, 		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_IN_ENDIAN,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRENDIAN_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_TILED_E,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_MAX_BURST,		16);
	rk_vdpu_regs_write(regs, HWIF_DEC_SCMD_DIS,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_ADV_PRE_DIS,		0);
	rk_vdpu_regs_write(regs, HWIF_APF_THRESHOLD,		8);

	rk_vdpu_regs_write(regs, HWIF_DEC_LATENCY,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_DATA_DISC_E,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUTSWAP32_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_INSWAP32_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRSWAP32_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_TIMEOUT_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_CLK_GATE_E,		1);
	rk_vdpu_regs_write(regs, HWIF_DEC_IRQ_DIS,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_E,			1);

	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_DIS,		0);
	rk_vdpu_regs_write(regs, HWIF_CH_8PIX_ILEAV_E,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_IRQ_STAT,		0);
	rk_vdpu_regs_write(regs, HWIF_DEC_IRQ,			0);

	/* set AXI RW IDs */
	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_RD_ID,		0xff);
	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_WR_ID,		0xff);

	/* global define */
	rk_vdpu_regs_write(regs, HWIF_DEC_MODE,			0);/*MODE_H264*/
	rk_vdpu_regs_write(regs, HWIF_PRED_BC_TAP_0_0,		1);
	rk_vdpu_regs_write(regs, HWIF_PRED_BC_TAP_0_1,		(u32) (-5));
	rk_vdpu_regs_write(regs, HWIF_PRED_BC_TAP_0_2,		20);

	rk_vdpu_regs_write(regs, HWIF_RLC_MODE_E, 		0);
	rk_vdpu_regs_write(regs, HWIF_CH_8PIX_ILEAV_E,		0);

	/* sps info */
	need_mvs	= (sps->profile_idc > 66)?(1):(0);
	mono_chrome	= (sps->chroma_format_idc == 0);
	rk_vdpu_regs_write(regs, HWIF_BLACKWHITE_E,
		sps->profile_idc >= 100 && sps->chroma_format_idc == 0);
	rk_vdpu_regs_write(regs, HWIF_FIELDPIC_FLAG_E,
		(sps->flags&V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY) != 0);
	rk_vdpu_regs_write(regs, HWIF_SEQ_MBAFF_E,
		(sps->flags&V4L2_H264_SPS_FLAG_MB_ADAPTIVE_FRAME_FIELD) != 0);
	rk_vdpu_regs_write(regs, HWIF_REF_FRAMES,
		sps->max_num_ref_frames);
	{
		u32 max_frame_num = sps->max_frame_num;
		u32 frame_num_len = 0;
		while (max_frame_num >> frame_num_len)
		    frame_num_len++;
		frame_num_len--;
		rk_vdpu_regs_write(regs, HWIF_FRAMENUM_LEN,
			frame_num_len);
	}
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_WIDTH,
		sps->pic_width_in_mbs);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_HEIGHT_P,
		sps->pic_height_in_map_units);
	rk_vdpu_regs_write(regs, HWIF_DIR_8X8_INFER_E,
		(sps->flags&V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE) != 0);
	rk_vdpu_regs_write(regs, HWIF_PICORD_COUNT_E,
		need_mvs);

	/* pps info */
	rk_vdpu_regs_write(regs, HWIF_CABAC_E,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE) != 0);
	rk_vdpu_regs_write(regs, HWIF_REFIDX0_ACTIVE,
		pps->num_ref_idx_l0_default_active_minus1 + 1);
	rk_vdpu_regs_write(regs, HWIF_REFIDX1_ACTIVE,
		pps->num_ref_idx_l1_default_active_minus1 + 1);
	rk_vdpu_regs_write(regs, HWIF_WEIGHT_PRED_E,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_WEIGHTED_PRED) != 0);
	rk_vdpu_regs_write(regs, HWIF_WEIGHT_BIPR_IDC,
		pps->weighted_bipred_idc);
	rk_vdpu_regs_write(regs, HWIF_INIT_QP,
		pps->pic_init_qp_minus26 + 26);
	rk_vdpu_regs_write(regs, HWIF_CH_QP_OFFSET,
		pps->chroma_qp_index_offset);
	rk_vdpu_regs_write(regs, HWIF_CH_QP_OFFSET2,
		pps->second_chroma_qp_index_offset);
	rk_vdpu_regs_write(regs, HWIF_FILT_CTRL_PRES,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT) != 0);
	rk_vdpu_regs_write(regs, HWIF_CONST_INTRA_E,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED) != 0);
	rk_vdpu_regs_write(regs, HWIF_RDPIC_CNT_PRES,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT) != 0);
	rk_vdpu_regs_write(regs, HWIF_8X8TRANS_FLAG_E,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE) != 0);
	rk_vdpu_regs_write(regs, HWIF_TYPE1_QUANT_E,
		(pps->pps_flags&V4L2_H264_PPS_FLAG_PIC_SCALING_MATRIX_PRESENT) != 0);

	if ((pps->pps_flags&V4L2_H264_PPS_FLAG_PIC_SCALING_MATRIX_PRESENT) != 0) {
		u32 j, tmp;
		u32 *table;
		u8 *scaling_list = (u8 *)data->scaling_matrix;
		struct rk3288_vpu_264_dec_priv_tbl *tbl =
			(struct rk3288_vpu_264_dec_priv_tbl *)hw_work->ext_run_data.priv_buf.vir_addr;

		/* copy cabac table first */
		memcpy(tbl->cabac_table, h264_cabac_table,
			sizeof(h264_cabac_table));

		/* TODO: copy poc table following cabac table */

		/* copy scaling matrix table following poc table */
		table = (u32 *)tbl->scaling_list;
		for (i = 0; i < 6; i++) {
			for(j = 0; j < 4; j++) {
				tmp = (scaling_list[i * 64 + 4 * j + 0] << 24) |
				      (scaling_list[i * 64 + 4 * j + 1] << 16) |
				      (scaling_list[i * 64 + 4 * j + 2] <<  8) |
				      (scaling_list[i * 64 + 4 * j + 3]);
				*table++ = tmp;
			}
		}
		for (i = 6; i < 8; i++) {
			for(j = 0; j < 16; j++) {
				tmp = (scaling_list[i * 64 + 4 * j + 0] << 24) |
				      (scaling_list[i * 64 + 4 * j + 1] << 16) |
				      (scaling_list[i * 64 + 4 * j + 2] <<  8) |
				      (scaling_list[i * 64 + 4 * j + 3]);
				*table++ = tmp;
			}
		}
	}

	/* init list for both P slice and B slice */
	if (!(slice->flags&V4L2_SLICE_FLAG_FIELD_PIC)) {
		h264_frame_list_init(regs, pics, slice->pic_order_cnt_lsb);
	} else {
		h264_field_list_init(regs, pics, slice->pic_order_cnt_lsb);
	}

	/* valid flag and long term flag generation */
	if (!(slice->flags&V4L2_SLICE_FLAG_FIELD_PIC)) {
		for(i = 0; i < 32; i++) {
			if (PIC_IS_LT_TERM(&pics[i/2], i&1)) {
				lt_flags	= (lt_flags << 1) | 1;
			} else {
				lt_flags  <<= 1;
			}
			if (PIC_IS_EXIST(&pics[i/2], i&1)) {
				vld_flags	= (vld_flags << 1) | 1;
			} else {
				vld_flags <<= 1;
			}
		}
	} else {
		for(i = 0; i < 16; i++) {
			if (PIC_IS_LT_TERM(&pics[i], PIC_FRAME)) {
				lt_flags	= (lt_flags << 1) | 1;
			} else {
				lt_flags  <<= 1;
			}
			if (PIC_IS_REF(&pics[i], PIC_FRAME)) {
				vld_flags	= (vld_flags << 1) | 1;
			} else {
				vld_flags <<= 1;
			}
		}
		lt_flags	<<= 16;
		vld_flags	<<= 16;
	}
	rk_vdpu_regs_write(regs, HWIF_REFER_LTERM_E, lt_flags);
	rk_vdpu_regs_write(regs, HWIF_REFER_VALID_E, vld_flags);

	/* setup pic_num for st and lt_idx for lt */
	for(i = 0; i < 16; i++) {
		if (PIC_IS_EXIST(&pics[i], PIC_FRAME)) {
			rk_vdpu_regs_write(regs, regs_pic_num[i], pics[i].frame_num);
		}
	}

	/* slice header info */
	rk_vdpu_regs_write(regs, HWIF_WRITE_MVS_E,
		need_mvs && (dec_param->nal_ref_idc != 0));
	rk_vdpu_regs_write(regs, HWIF_PPS_ID,
		slice->pic_parameter_set_id);
	rk_vdpu_regs_write(regs, HWIF_FRAMENUM,
		slice->frame_num);
	rk_vdpu_regs_write(regs, HWIF_PIC_INTERLACE_E,
		!(sps->flags&V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY) &&
		 (sps->flags&V4L2_H264_SPS_FLAG_MB_ADAPTIVE_FRAME_FIELD ||
		 (slice->flags&V4L2_SLICE_FLAG_FIELD_PIC)));
	rk_vdpu_regs_write(regs, HWIF_PIC_FIELDMODE_E,
		(slice->flags&V4L2_SLICE_FLAG_FIELD_PIC) != 0);
	rk_vdpu_regs_write(regs, HWIF_PIC_TOPFIELD_E,
		!(slice->flags&V4L2_SLICE_FLAG_BOTTOM_FIELD));
	rk_vdpu_regs_write(regs, HWIF_IDR_PIC_E,
		dec_param->idr_pic_flag);
	rk_vdpu_regs_write(regs, HWIF_IDR_PIC_ID,
		slice->idr_pic_id);
	rk_vdpu_regs_write(regs, HWIF_REFPIC_MK_LEN,
		slice->dec_ref_pic_marking_bitsize);
	/* TODO: send poc_len */
	rk_vdpu_regs_write(regs, HWIF_POC_LENGTH,
		0/*slice->poc_len*/);

	/* memory info */
	/* TODO: here need to access source stream to get start code flag */
	have_start_code = check_start_code((u8*)data->src_buf);
	rk_vdpu_regs_write(regs, HWIF_START_CODE_E,
		have_start_code);
	rk_vdpu_regs_write(regs, HWIF_STRM_START_BIT,
		slice->slice_data_offset);
	rk_vdpu_regs_write(regs, HWIF_RLC_VLC_BASE,
		data->src_buf);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_BASE,
		data->dst_buf);
	if (need_mvs) {
		u32 mv_offset = sps->pic_width_in_mbs * 16 *
				sps->pic_height_in_map_units * 16 * 3 / 2;
		rk_vdpu_regs_write(regs, HWIF_DIR_MV_BASE,
			data->dst_buf + mv_offset);
	}

	/* fill dpb buffer address */
	for (i = 0; i < 16; i++) {
		uint32_t phy_addr = 0;
		if (PIC_IS_EXIST(&pics[i], PIC_FRAME)) {
			phy_addr = pics[i].addr;
		} else {
			phy_addr = data->dst_buf;
		}
		rk_vdpu_regs_write(regs, regs_ref_base[i], phy_addr);
	}

	rk_vdpu_regs_write(regs, HWIF_STREAM_LEN,  data->src_size);
	rk_vdpu_regs_write(regs, HWIF_QTABLE_BASE, data->priv_buf);

	/* send register file to vcodec by queue work */
	{
		hw_work->ctx = ctx;
		INIT_WORK(&hw_work->work, rockchip_vdpu_task_func);
		queue_work(ctx->hw_ctx.work_queue, &hw_work->work);
	}
	return;
}

static void rockchip_vdpu_task_func(struct work_struct *work)
{
	int ret = 0;
	struct rk3288_vpu_hw_work *hw_work = container_of(work,
					     struct rk3288_vpu_hw_work,
					     work);
	struct rk3288_vpu_ctx *ctx = hw_work->ctx;
	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;
	struct rk3288_vpu_run_data *data = &ctx->run.data;
	
	struct memory_area regs = {
		.data = (void *)hw_work->get_reg_buf_func(hw_work),
		.size = hw_work->get_reg_buf_size_func(hw_work),
	};
	/* write regs buf to hw */
	vcodec_set_reg(&regs, hw_ctx->session_id);
	/* trigger encode and wait for result */
	ret = vcodec_get_reg(&regs, hw_ctx->session_id);
		
	rk3288_vpu_run_done(ctx, data, ret);
	free_work_data(ctx, hw_work);
}

void rk3288_vpu_h264_dec_run_done(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_h264_dec_run_data *data, int result)
{

}

#define BASE(i)			HWIF_DCT_STRM ## i ## _BASE
static const u32 _dct_base_id[] = {
	HWIF_VP6HWPART2_BASE,
	BASE(1), BASE(2), BASE(3), BASE(4), BASE(5), BASE(6), BASE(7)
};

#define OFFSET(i)		HWIF_DCT ## i ## _START_BIT
static const u32 _dct_start_bit[] = {
	HWIF_STRM_START_BIT,
	OFFSET(1), OFFSET(2), OFFSET(3), OFFSET(4),
	OFFSET(5), OFFSET(6), OFFSET(7)
};

#define VP8_DEC_REG_SIZE 100

/* use by work queue */
struct rk3288_vpu_vp8_ext_run_data {
	u32 *reg_buf;
	size_t reg_buf_size;
};

static u32* vp8_dec_get_reg_buf(struct rk3288_vpu_hw_work *hw_work)
{
	return ((struct rk3288_vpu_vp8_ext_run_data*)hw_work->ext_run_data)->reg_buf;
}

static size_t vp8_dec_get_reg_buf_size(struct rk3288_vpu_hw_work *hw_work)
{
	return ((struct rk3288_vpu_vp8_ext_run_data*)hw_work->ext_run_data)->reg_buf_size;
}

static void vp8_dec_free_ext_work_data(struct rk3288_vpu_ctx *ctx, void *data)
{
	struct rk3288_vpu_vp8_ext_run_data *ext_run_data = (struct rk3288_vpu_vp8_ext_run_data *)data;
	
	kfree(ext_run_data->reg_buf);
	kfree(data);
}

static int vp8_dec_malloc_ext_work_data(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_hw_work *hw_work)
{
	u32 *reg_file = NULL;
	struct rk3288_vpu_vp8_ext_run_data *ext_run_data = kzalloc(sizeof(rk3288_vpu_vp8_ext_run_data), GFP_KERNEL);
	
	if(NULL == ext_run_data){
		vpu_err("allocate vp8 ext_run_data failed\n");
		return -ENOMEM;
	}
	reg_file = kzalloc(VP8_DEC_REG_SIZE * sizeof(u32), GFP_KERNEL);
	if(NULL == reg_file) {
		vpu_err("allocate vp8 reg_file failed\n");
		kfree(ext_run_data);
		return -ENOMEM;
	}
	
	ext_run_data->reg_buf = reg_file;
	ext_run_data->reg_buf_size = VP8_DEC_REG_SIZE * sizeof(u32);
	hw_work->ext_run_data = (void*)ext_run_data;
	hw_work->ext_free_func = vp8_dec_free_ext_work_data;
	hw_work->get_reg_buf_func = vp8_dec_get_reg_buf;
	hw_work->get_reg_buf_size_func = vp8_dec_get_reg_buf_size;
	
	return 0;
}

void rk3288_vpu_vp8_dec_run(struct struct rk3288_vpu_ctx *ctx,
		         struct rk3288_vpu_vp8_dec_run_data *data)
{
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	struct rk3288_vpu_hw_work *hw_work = NULL;
	u32 mb_width, mb_height;
	
	if(malloc_work_data(ctx, &hw_work, vp8_dec_malloc_ext_work_data) != 0) {
		rk3288_vpu_run_done(ctx, data, -ENOMEM);
		return;
	}
	
	regs->regs_base = vp8_dec_get_reg_buf(hw_work);
	regs->regs_size = VP8_DEC_REG_SIZE;
	regs->regs_log  = 0;

	/* init register file */
	memset(regs, 0, sizeof(rk_vdpu_regs));

	/* set segment map address */
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_BASE, data->segment_buf);

	/* set frame dimensions */
	mb_width = (data->width+ 15) >> 4;
	mb_height = (data->height + 15) >> 4;
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_WIDTH, mb_width & 0x1FF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_HEIGHT_P, mb_height & 0xFF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_W_EXT, mb_width >> 9);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_H_EXT, mb_height >> 8);

	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_DIS, 0);

	/* set output frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_BASE, data->dst_buf);

	/* set reference frame address */
	if (data->key_frame) {
		/* TODO: vpu_mem_judge_iommu always return 0? */
		u32 uv_base = data->dst_buf + ((mb_width * mb_height) << 8);

		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, uv_base);
	} else if (data->ref_buf) {
		/* TODO: use (data->ref_buf != null) to judge ref buf is enough? */
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, data->ref_buf);
	} else {
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, data->dst_buf);
	}

	/* 
	 * set golden reference frame buffer address 
	 * TODO: vpu_mem_judge_iommu always return 0?
	 * TODO: use (data->golden_buf != null) to judge golden buf is enough?
	 */
	if (data->golden_buf) {
		rk_vdpu_regs_write(regs, HWIF_REFER4_BASE, data->golden_buf);
		rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, data->ref_sign_bias[0]);
	} else {
		rk_vdpu_regs_write(regs, HWIF_REFER4_BASE, data->dst_buf);
	}

	/* 
	 * set alternate reference frame buffer address
	 * TODO: vpu_mem_judge_iommu always return 0?
	 * TODO: use (data->alternate_buf != null) to judge alternate buf is enough?
	 */
	if (data->alternate_buf) {
		rk_vdpu_regs_write(regs, HWIF_REFER5_BASE, data->alternate_buf);
		rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, data->ref_sign_bias[1]);
	} else {
		rk_vdpu_regs_write(regs, HWIF_REFER5_BASE, data->dst_buf);
	}

	rk_vdpu_regs_write(regs, HWIF_PIC_INTER_E, !data->key_frame);
	rk_vdpu_regs_write(regs, HWIF_SKIP_MODE, !data->coeff_skip_mode);

	/* set loop filter */
	rk_vdpu_regs_write(regs, HWIF_FILT_TYPE, data->loop_filter_type);
	rk_vdpu_regs_write(regs, HWIF_FILT_SHARPNESS, data->loop_filter_sharpness);
	if (!data->segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, data->loop_filter_level);
	} else if (data->segment_filter_mode) {
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, data->segment_filter[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, data->segment_filter[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, data->segment_filter[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, data->segment_filter[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, 
			CLIP3(0, 63, data->loop_filter_level + data->segment_filter[0]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, 
			CLIP3(0, 63, data->loop_filter_level + data->segment_filter[1]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, 
			CLIP3(0, 63, data->loop_filter_level + data->segment_filter[2]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, 
			CLIP3(0, 63, data->loop_filter_level + data->segment_filter[3]))
	}

	rk_vdpu_regs_write(regs, HWIF_SEGMENT_E, data->segmentation_enabled);
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_UPD_E, data->segmentation_map_update);

	rk_vdpu_regs_write(regs, HWIF_FILTERING_DIS, data->loop_filter_level == 0);

	/* full pell chroma mvs for VP8 version 3 */
	rk_vdpu_regs_write(regs, HWIF_CH_MV_RES, data->vp_version != 3);
	
	rk_vdpu_regs_write(regs, HWIF_BILIN_MC_E, 
		data->dec_mode == VP8HWD_VP8 && (data->vp_version & 0x3));

	/* first bool decoder status */
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_VALUE, (data->bool_value >> 24) & (0xFFU));
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_RANGE, data->bool_range & (0xFFU));

	/* set quantization parameters */
	if (!data->segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, data->qp_y_ac);
	} else if (data->segment_filter_mode){
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, data->segment_qp[0]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, data->segment_qp[1]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, data->segment_qp[2]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, data->segment_qp[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, 
			CLIP3(0, 127, data->qp_y_ac + data->segment_qp[0]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, 
			CLIP3(0, 127, data->qp_y_ac + data->segment_qp[1]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, 
			CLIP3(0, 127, data->qp_y_ac + data->segment_qp[2]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, 
			CLIP3(0, 127, data->qp_y_ac + data->segment_qp[3]));
	}

	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, data->qp_y_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_1, data->qp_y2_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_2, data->qp_y2_ac);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_3, data->qp_ch_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_4, data->qp_ch_ac);

	if (data->mode_ref_lf_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, data->mb_ref_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, data->mb_ref_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, data->mb_ref_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, data->mb_ref_lf_delta[3]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, data->mb_mode_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, data->mb_mode_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, data->mb_mode_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, data->mb_mode_lf_delta[3]);
	} else {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, 0);
	}

	/* 
	 * TODO: prediction filter taps
	 * normal 6-tap filters
	 */
	if ((data->vp_version & 0x03) == 0) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; i < 4; j++)
				//rk_vdpu_regs_write(regs, _tap_reg_id[i][j], mc_filter[i][j + 1]);

			if (i == 2) {
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_M1, mc_filter[i][0]);
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_4, mc_filter[i][5]);
			} else if (i == 4) {
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_M1, mc_filter[i][0]);
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_4, mc_filter[i][5]);
			} else if (i == 6) {
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_M1, mc_filter[i][0]);
				//rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_4, mc_filter[i][5]);
			}
		}
	}

	/* set control partition */
	{
		u32 i, tmp;
		u32 hw_bit_pos;
		u32 tmp_addr;
		u32 tmp2;
		u32 byte_offset;
		u32 extra_bytes_packed = 0;
		u32 strm_bus_address = data->stream_buf;
		u32 frame_tag_size = data->vp_version >= 1 ? 3 : 4;

		tmp = (data->stream_start_bit_pos) * 8 + (8 - data->stream_count);

		if (frame_tag_size == 4)
			tmp += 8;

		if (data->dec_mode == VP8HWD_VP8 && data->key_frame)
			extra_bytes_packed += 7;

		tmp += extra_bytes_packed * 8;
		tmp_addr = tmp / 8;
		hw_bit_pos = (tmp_addr & DEC_8190_ALIGN_MASK) * 8;
		tmp_addr &= (~DEC_8190_ALIGN_MASK);    /* align the base */

		hw_bit_pos += tmp & 0x7;
		
		byte_offset = tmp_addr;
		/* TODO: vpu_mem_judge_iommu always return 0? */
		tmp_addr += strm_bus_address;

		/* control partition */
		rk_vdpu_regs_write(regs, HWIF_VP6HWPART1_BASE, tmp_addr);
		rk_vdpu_regs_write(regs, HWIF_STRM1_START_BIT, hw_bit_pos);

		/* calculate dct partition length here instead */
		tmp = data.stream_end_pos + frame_tag_size - data->dct_partition_offsets[0];
		tmp += (data->nbr_dct_partitions - 1) * 3;
		tmp2 = extra_bytes_packed + data->dct_partition_offsets[0];
		tmp += (tmp2 & 0x7);
		rk_vdpu_regs_write(regs, HWIF_STREAM_LEN, tmp);

		/* control partition length */
		tmp = data->offset_to_dct_parts + frame_tag_size - (byte_offset - extra_bytes_packed);
		rk_vdpu_regs_write(regs, HWIF_STREAM1_LEN, tmp);

		/* number of dct partitions */
		rk_vdpu_regs_write(regs, HWIF_COEFFS_PART_AM, data->nbr_dct_partitions - 1);

		/* base addresses and bit offsets of dct partitions */
		for (i = 0; i < data->nbr_dct_partitions; i++) {
			/* TODO: vpu_mem_judge_iommu always return 0? */
			tmp_addr = strm_bus_address + extra_bytes_packed + data->dct_partition_offsets[i];
			byte_offset = tmp_addr & 0x7;
			rk_vdpu_regs_write(regs, _dct_base_id[i], tmp_addr & 0xFFFFFFF8);
			rk_vdpu_regs_write(regs, _dct_start_bit[i], byte_offset * 8);
		}
	}

	/* start decode */
	rk_vdpu_regs_write(regs, HWIF_DEC_E, 1);

	/* TODO: send register file to vcodec by queue work */
	{
		hw_work->ctx = ctx;
		INIT_WORK(&hw_work->work, rockchip_vdpu_task_func);
		queue_work(ctx->hw_ctx.work_queue, &hw_work->work);
	}
}

void rk3288_vpu_vp8_dec_run_done(struct rk3288_vpu_ctx *ctx,
                 struct rk3288_vpu_vp8_dec_run_data *data)
{
	/* TODO: rollback inst->entropy probabilities if refresh is not set */

	/* copy buffer to alternate */
	if (data->copy_buffer_to_alternate == 1) {
		data->alternate_buf = data->ref_buf;
	} else if (data->copy_buffer_to_alternate == 2){
		data->alternate_buf = data->golden_buf;
	}

	/* copy buffer to golden */
	if (data->copy_buffer_to_golden == 1) {
		data->golden_buf = data->ref_buf;
	} else if (data->copy_buffer_to_golden == 2) {
		data->golden_buf = data->alternate_buf;
	}
	
	return 0;
}
