/* Copyright 2014 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "rk3288_vpu_hw.h"
#include "rk3288_vpu_hw_h264d.h"
#include <linux/types.h>
#include <linux/sort.h>
#include "rk3288_vpu_regs.h"

#include "rk3288_vpu_common.h"

#define REG_NUM_9190_DEC		60
#define REG_NUM_9190_PP			41
#define REG_NUM_9190_DEC_PP		(REG_NUM_9190_DEC + REG_NUM_9190_PP)

#define REGS_VALUES(pre, post) \
	{pre##post##_BASE, pre##post##_MASK, pre##post##_LSB}

#define REGS_ARRAY16_DEFINITION(name) \
	REGS_##name##_VALUES(0), REGS_##name##_VALUES(1),	\
	REGS_##name##_VALUES(2), REGS_##name##_VALUES(3),	\
	REGS_##name##_VALUES(4), REGS_##name##_VALUES(5),	\
	REGS_##name##_VALUES(6), REGS_##name##_VALUES(7),	\
	REGS_##name##_VALUES(8), REGS_##name##_VALUES(9),	\
	REGS_##name##_VALUES(10), REGS_##name##_VALUES(11),	\
	REGS_##name##_VALUES(12), REGS_##name##_VALUES(13),	\
	REGS_##name##_VALUES(14), REGS_##name##_VALUES(15)

#define REGS_LIST0_VALUES(index) \
	REGS_VALUES(HWIF_BINIT_RLIST_F, index)

#define REGS_LIST1_VALUES(index) \
	REGS_VALUES(HWIF_BINIT_RLIST_B, index)

#define REGS_LISTP_VALUES(index) \
	REGS_VALUES(HWIF_PINIT_RLIST_F, index)

static const u32 regs_list0[16][3] = {
	REGS_ARRAY16_DEFINITION(LIST0)
};

static const u32 regs_list1[16][3] = {
	REGS_ARRAY16_DEFINITION(LIST1)
};

static const u32 regs_listP[16][3] = {
	REGS_ARRAY16_DEFINITION(LISTP)
};

static void regs_write_lists(u32 *regs, const uint8_t *listP,
		const uint8_t *list0, const uint8_t *list1)
{
	int i = 0;
	for(i = 0; i < 16; i++) {
		RK3288_REGS_WR(regs, regs_listP[i][0], regs_listP[i][1],
				regs_listP[i][2], listP[i*2]);
		RK3288_REGS_WR(regs, regs_list0[i][0], regs_list0[i][1],
				regs_list0[i][2], list0[i*2]);
		RK3288_REGS_WR(regs, regs_list1[i][0], regs_list1[i][1],
				regs_list1[i][2], list1[i*2]);
	}
	vpu_debug(2, "listP:\n");
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		listP[ 0], listP[ 1], listP[ 2], listP[ 3],
		listP[ 4], listP[ 5], listP[ 6], listP[ 7],
		listP[ 8], listP[ 9], listP[10], listP[11],
		listP[12], listP[13], listP[14], listP[15]);
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		listP[16], listP[17], listP[18], listP[19],
		listP[20], listP[21], listP[22], listP[23],
		listP[24], listP[25], listP[26], listP[27],
		listP[28], listP[29], listP[30], listP[31]);
	vpu_debug(2, "list0:\n");
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		list0[ 0], list0[ 1], list0[ 2], list0[ 3],
		list0[ 4], list0[ 5], list0[ 6], list0[ 7],
		list0[ 8], list0[ 9], list0[10], list0[11],
		list0[12], list0[13], list0[14], list0[15]);
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		list0[16], list0[17], list0[18], list0[19],
		list0[20], list0[21], list0[22], list0[23],
		list0[24], list0[25], list0[26], list0[27],
		list0[28], list0[29], list0[30], list0[31]);
	vpu_debug(2, "list1:\n");
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		list1[ 0], list1[ 1], list1[ 2], list1[ 3],
		list1[ 4], list1[ 5], list1[ 6], list1[ 7],
		list1[ 8], list1[ 9], list1[10], list1[11],
		list1[12], list1[13], list1[14], list1[15]);
	vpu_debug(2, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		list1[16], list1[17], list1[18], list1[19],
		list1[20], list1[21], list1[22], list1[23],
		list1[24], list1[25], list1[26], list1[27],
		list1[28], list1[29], list1[30], list1[31]);
}

#define REGS_REF_BASE_VALUES(index) \
	REGS_VALUES(HWIF_REFER, index##_BASE)

#define REGS_PIC_NUM_VALUES(index) \
	REGS_VALUES(HWIF_REFER, index##_NBR)

static const u32 regs_ref_base[16][3] = {
	REGS_ARRAY16_DEFINITION(REF_BASE)
};

static const u32 regs_pic_num[16][3] = {
	REGS_ARRAY16_DEFINITION(PIC_NUM)
};

#define H264D_TBL_SIZE sizeof(struct rk3288_vpu_h264d_priv_tbl)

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

int rk3288_vpu_h264d_init(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	ctx->hw.h264d.priv_tbl_buf = dma_alloc_coherent(vpu->dev,
		H264D_TBL_SIZE, &ctx->hw.h264d.priv_tbl_buf_dma, GFP_KERNEL);
	if (!ctx->hw.h264d.priv_tbl_buf) {
		vpu_err("allocate h264 priv_tbl_buf failed\n");
		return -ENOMEM;
	}
	ctx->hw.h264d.stream_buf = dma_alloc_coherent(vpu->dev,
		SZ_512K, &ctx->hw.h264d.stream_buf_dma, GFP_KERNEL);
	ctx->hw.h264d.frame_count = 0;
	ctx->hw.h264d.record_idx  = 0;
	memset(ctx->hw.h264d.unreferened_poc, 0xff, sizeof(ctx->hw.h264d.unreferened_poc));
	return 0;
}

void rk3288_vpu_h264d_exit(struct rk3288_vpu_ctx *ctx)
{
	dma_free_coherent(ctx->dev->dev, H264D_TBL_SIZE,
		ctx->hw.h264d.priv_tbl_buf, ctx->hw.h264d.priv_tbl_buf_dma);
	dma_free_coherent(ctx->dev->dev, H264D_TBL_SIZE,
		ctx->hw.h264d.stream_buf, ctx->hw.h264d.stream_buf_dma);
}

extern void rk3288_vpu_decode(struct rk3288_vpu_dev *vpu, const u32 *regs);/* TODO, remove this */

void rk3288_vpu_h264d_run(struct rk3288_vpu_ctx *ctx)
{
	u32 need_mvs	= 0;
	u32 mono_chrome	= 0;
	dma_addr_t dst_dma;
	u32 i;
	u32 longterm_flags = 0;
	u32 valid_flags = 0;
	u8 *src = ctx->hw.h264d.stream_buf;
	struct rk3288_vpu_h264d_priv_tbl *tbl =
		(struct rk3288_vpu_h264d_priv_tbl *)ctx->hw.h264d.priv_tbl_buf;

	const struct v4l2_ctrl_h264_sps *sps = ctx->run.h264d.sps;
	const struct v4l2_ctrl_h264_pps *pps = ctx->run.h264d.pps;
	const struct v4l2_ctrl_h264_scaling_matrix *scaling = ctx->run.h264d.scaling_matrix;
	const struct v4l2_ctrl_h264_slice_param *slice = ctx->run.h264d.slice_param;
	const struct v4l2_ctrl_h264_decode_param *dec_param = ctx->run.h264d.decode_param;
	struct v4l2_h264_dpb_entry *pics = dec_param->dpb;

	u32 regs[REG_NUM_9190_DEC_PP];
	u8 frame_mbs_only_flag = (sps->flags & V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY) ? 1 : 0;
	u8 mb_adaptive_frame_field_flag = (sps->flags & V4L2_H264_SPS_FLAG_MB_ADAPTIVE_FRAME_FIELD) ? 1 : 0;
	u8 direct_8x8_inference_flag = (sps->flags & V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE) ? 1 : 0;
	u8 entropy_coding_mode_flag = (pps->flags & V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE) ? 1 : 0;
	u8 weighted_pred_flag = (pps->flags & V4L2_H264_PPS_FLAG_WEIGHTED_PRED) ? 1 : 0;
	u8 deblocking_filter_control_present_flag = (pps->flags & V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT) ? 1 : 0;
	u8 constrained_intra_pred_flag = (pps->flags & V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED) ? 1 : 0;
	u8 redundant_pic_cnt_present_flag = (pps->flags & V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT) ? 1 : 0;
	u8 transform_8x8_mode_flag = (pps->flags & V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE) ? 1 : 0;
	u8 pic_scaling_matrix_present_flag = (pps->flags & V4L2_H264_PPS_FLAG_PIC_SCALING_MATRIX_PRESENT) ? 1 : 0;
	u8 field_pic_flag = (slice->flags & V4L2_SLICE_FLAG_FIELD_PIC) ? 1 : 0;
	u8 bottom_field_flag = (slice->flags & V4L2_SLICE_FLAG_BOTTOM_FIELD) ? 1 : 0;
	u8 listP[16], list0[16], list1[16];
	u16 pocs[16];

	vpu_debug(2, "frame %4d ref_idc %d start decoding\n",
		ctx->hw.h264d.frame_count, dec_param->nal_ref_idc);
	ctx->hw.h264d.frame_count++;

	memset(regs, 0, sizeof(regs));

#if 0
	/* scan and mark unreference frame */
	for (i = 0; i < 16; i++) {
		u16 poc = pics[i].top_field_order_cnt;
		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_ACTIVE) {
			u32 j;
			for (j = 0; j < 16; j++) {
				if (poc == ctx->hw.h264d.unreferened_poc[j]) {
					pics[i].flags &= ~V4L2_H264_DPB_ENTRY_FLAG_ACTIVE;
					vpu_debug(2, "remove poc %d\n", poc);
					break;
				}
			}
		}
		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_ACTIVE) {
			pocs[i] = poc;
		} else {
			pocs[i] = (u16)-1;
		}
	}
	for (i = 0; i < 16; i++) {
		listP[i] = list0[i] = list1[i] = i;
	}
	for (i = 0; i < 16; i++) {
	}
#endif

	/* hardware basic info init */
	RK3288_REGS_WRITE(regs, HWIF_DEC_TIMEOUT_E, 		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_OUT_ENDIAN, 		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_STRENDIAN_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_MAX_BURST,		16);
	RK3288_REGS_WRITE(regs, HWIF_APF_THRESHOLD,		8);

	RK3288_REGS_WRITE(regs, HWIF_DEC_OUTSWAP32_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_INSWAP32_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_STRSWAP32_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_TIMEOUT_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_CLK_GATE_E,		1);
	RK3288_REGS_WRITE(regs, HWIF_DEC_E,			1);

	/* set AXI RW IDs */
	RK3288_REGS_WRITE(regs, HWIF_DEC_AXI_RD_ID,		0xff);
	RK3288_REGS_WRITE(regs, HWIF_DEC_AXI_WR_ID,		0xff);

	/* global define */
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_0,		1);
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_1,		(u32) (-5));
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_2,		20);

	/* sps info */
	need_mvs	= (sps->profile_idc > 66)?(1):(0);
	mono_chrome	= (sps->chroma_format_idc == 0);
	RK3288_REGS_WRITE(regs, HWIF_BLACKWHITE_E,
		sps->profile_idc >= 100 && sps->chroma_format_idc == 0);
	RK3288_REGS_WRITE(regs, HWIF_FIELDPIC_FLAG_E, !frame_mbs_only_flag);
	RK3288_REGS_WRITE(regs, HWIF_SEQ_MBAFF_E, mb_adaptive_frame_field_flag);
	RK3288_REGS_WRITE(regs, HWIF_REF_FRAMES,
		sps->max_num_ref_frames);
	{
		u32 max_frame_num = 1 << (sps->log2_max_frame_num_minus4 + 4);
		u32 frame_num_len = 0;
		while (max_frame_num >> frame_num_len)
		    frame_num_len++;
		frame_num_len--;
		RK3288_REGS_WRITE(regs, HWIF_FRAMENUM_LEN, frame_num_len);
	}
	RK3288_REGS_WRITE(regs, HWIF_PIC_MB_WIDTH,
		sps->pic_width_in_mbs_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_PIC_MB_HEIGHT_P,
		sps->pic_height_in_map_units_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_DIR_8X8_INFER_E, direct_8x8_inference_flag);
	RK3288_REGS_WRITE(regs, HWIF_PICORD_COUNT_E,
		need_mvs);

	/* pps info */
	RK3288_REGS_WRITE(regs, HWIF_CABAC_E, entropy_coding_mode_flag);
	RK3288_REGS_WRITE(regs, HWIF_REFIDX0_ACTIVE,
		pps->num_ref_idx_l0_default_active_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_REFIDX1_ACTIVE,
		pps->num_ref_idx_l1_default_active_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_WEIGHT_PRED_E, weighted_pred_flag);
	RK3288_REGS_WRITE(regs, HWIF_WEIGHT_BIPR_IDC, pps->weighted_bipred_idc);
	RK3288_REGS_WRITE(regs, HWIF_INIT_QP, pps->pic_init_qp_minus26 + 26);
	RK3288_REGS_WRITE(regs, HWIF_CH_QP_OFFSET,
		pps->chroma_qp_index_offset);
	RK3288_REGS_WRITE(regs, HWIF_CH_QP_OFFSET2,
		pps->second_chroma_qp_index_offset);


	RK3288_REGS_WRITE(regs, HWIF_FILT_CTRL_PRES,
		deblocking_filter_control_present_flag);
	RK3288_REGS_WRITE(regs, HWIF_CONST_INTRA_E,
		constrained_intra_pred_flag);
	RK3288_REGS_WRITE(regs, HWIF_RDPIC_CNT_PRES,
		redundant_pic_cnt_present_flag);
	RK3288_REGS_WRITE(regs, HWIF_8X8TRANS_FLAG_E,
		transform_8x8_mode_flag);
	RK3288_REGS_WRITE(regs, HWIF_TYPE1_QUANT_E,
		pic_scaling_matrix_present_flag);

	/* TODO: hardcode table now, when struct is done will be removed */
	memcpy(tbl->cabac_table, h264_cabac_table, sizeof(tbl->cabac_table));
	for (i = 0; i < 16; i++) {
		tbl->poc[i*2+0] = pics[i].top_field_order_cnt;
		tbl->poc[i*2+1] = pics[i].bottom_field_order_cnt;
		vpu_debug(2, "poc [%02d]: %08x %08x\n", i,
			tbl->poc[i*2+0], tbl->poc[i*2+1]);
	}

	tbl->poc[32] = dec_param->top_field_order_cnt;
	tbl->poc[33] = dec_param->bottom_field_order_cnt;
	vpu_debug(2, "poc curr: %08x %08x\n", i,
		tbl->poc[32], tbl->poc[33]);

	memcpy(tbl->scaling_list, scaling, sizeof(tbl->scaling_list));

	/*
	 * TODO: add longterm flag and valid flags to header
	 */
	for (i = 0; i < 16; i++) {
		valid_flags    <<= 1;
		longterm_flags <<= 1;
		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_ACTIVE)
			valid_flags    |= 1;
		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_LONG_TERM)
			longterm_flags |= 1;
	}
	valid_flags    <<= 16;
	longterm_flags <<= 16;
	RK3288_REGS_WRITE(regs, HWIF_REFER_LTERM_E, longterm_flags);
	RK3288_REGS_WRITE(regs, HWIF_REFER_VALID_E, valid_flags);

	for(i = 0; i < 16; i++) {
		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_ACTIVE) {
			if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_LONG_TERM) {
				RK3288_REGS_WR(regs, regs_pic_num[i][0],
						     regs_pic_num[i][1],
						     regs_pic_num[i][2],
						     pics[i].pic_num);
			} else {
				RK3288_REGS_WR(regs, regs_pic_num[i][0],
						     regs_pic_num[i][1],
						     regs_pic_num[i][2],
						     pics[i].frame_num);
			}
		}
	}

	/* slice header info */
	RK3288_REGS_WRITE(regs, HWIF_PPS_ID, slice->pic_parameter_set_id);
	RK3288_REGS_WRITE(regs, HWIF_FRAMENUM, slice->frame_num);

	RK3288_REGS_WRITE(regs, HWIF_PIC_INTERLACE_E,!frame_mbs_only_flag &&
		(mb_adaptive_frame_field_flag|| field_pic_flag));
	RK3288_REGS_WRITE(regs, HWIF_PIC_FIELDMODE_E,
		field_pic_flag);

	RK3288_REGS_WRITE(regs, HWIF_PIC_TOPFIELD_E,
		!bottom_field_flag);
	RK3288_REGS_WRITE(regs, HWIF_IDR_PIC_E,
		dec_param->idr_pic_flag);
	RK3288_REGS_WRITE(regs, HWIF_IDR_PIC_ID,
		slice->idr_pic_id);
	RK3288_REGS_WRITE(regs, HWIF_REFPIC_MK_LEN,
		slice->dec_ref_pic_marking_bit_size);
	RK3288_REGS_WRITE(regs, HWIF_POC_LENGTH,
		slice->pic_order_cnt_bit_size);

	/*
	 * TODO: Temporal workaround on start code when the flow is unchanged
	 */
	{
		static u8 start_code[3] = {0, 0, 1};
		u8 *orig = vb2_plane_vaddr(ctx->run.src->b, 0);
		u32 offset = 0;
		u32 slice_len = 0;
		for (i = 0; i < dec_param->num_slices; i++) {
			slice_len = slice[i].size;
			memcpy(src + offset, start_code, 3);
			memcpy(src + offset + 3, orig, slice_len);
			offset += slice_len + 3;
			orig   += slice_len;
		}
	}

	/* memory info */
	/* TODO RK3288_REGS_WRITE(regs, HWIF_START_CODE_E,
		slice->dec_have_start_code_flag); */
	RK3288_REGS_WRITE(regs, HWIF_START_CODE_E, 1);

	RK3288_REGS_WRITE(regs, HWIF_CH_8PIX_ILEAV_E, 0);
	RK3288_REGS_WRITE(regs, HWIF_STRM_START_BIT,
		0/*TODO, not 0, should be replaced by slice->slice_data_offset */);
	//RK3288_REGS_WRITE(regs, HWIF_RLC_VLC_BASE,
	//	vb2_dma_contig_plane_dma_addr(ctx->run.src->b, 0));
	RK3288_REGS_WRITE(regs, HWIF_RLC_VLC_BASE,
		ctx->hw.h264d.stream_buf_dma);

	dst_dma = vb2_dma_contig_plane_dma_addr(ctx->run.dst->b, 0);
	RK3288_REGS_WRITE(regs, HWIF_DEC_OUT_BASE, dst_dma);
	if (need_mvs) {
		u32 pic_width_in_mbs = sps->pic_width_in_mbs_minus1 + 1;
		u32 pic_height_in_map_units = sps->pic_height_in_map_units_minus1 + 1;
		u32 pic_size_in_mbs = pic_width_in_mbs
			* pic_height_in_map_units;
		u32 mv_offset = pic_size_in_mbs * 256 * 3 / 2
			+(bottom_field_flag ? (pic_width_in_mbs * 32) : 0);
		RK3288_REGS_WRITE(regs, HWIF_DIR_MV_BASE,
			dst_dma + mv_offset);
		RK3288_REGS_WRITE(regs, HWIF_WRITE_MVS_E, 1);
	}

	/* TODO, fill dpb buffer address, need status[2] */
	/*
	for (i = 0; i < 16; i++) {
		if (((dpb[i].status[0] > PIC_NON_EXISTING) &&
		     (dpb[i].status[0] != PIC_EMPTY)) &&
		    ((dpb[i].status[1] > PIC_NON_EXISTING) &&
		     (dpb[i].status[1] != PIC_EMPTY))) {
			RK3288_REGS_WR(regs,
				regs_ref_base[i][0],
				regs_ref_base[i][1],
				regs_ref_base[i][2],
				ctx->run.h264d.dpb_buf[i]);
		} else {
			RK3288_REGS_WR(regs,
				regs_ref_base[i][0],
				regs_ref_base[i][1],
				regs_ref_base[i][2],
				dst_dma);
		}
	}
	*/
	for(i = 0; i < 16; i++) {
		struct vb2_buffer *buf;

		if (pics[i].flags & V4L2_H264_DPB_ENTRY_FLAG_ACTIVE) {
			vpu_debug(2, "pic[%02d] index %2d valid   poc %2d\n",
				i, pics[i].buf_index, pics[i].top_field_order_cnt);
			buf = ctx->dst_bufs[pics[i].buf_index].b;
		} else {
			vpu_debug(2, "pic[%02d] index %2d invalid poc %2d\n",
				i, pics[i].buf_index, pics[i].top_field_order_cnt);
			buf = ctx->run.dst->b;
		}

		RK3288_REGS_WR(regs, regs_ref_base[i][0],
				regs_ref_base[i][1], regs_ref_base[i][2],
				vb2_dma_contig_plane_dma_addr(buf, 0));
	}
	vpu_debug(2, "pic dest index %d\n", ctx->run.dst->b->v4l2_buf.index);

	RK3288_REGS_WRITE(regs, HWIF_STREAM_LEN,
				vb2_get_plane_payload(ctx->run.src->b, 0) +
				3 * dec_param->num_slices);
	RK3288_REGS_WRITE(regs, HWIF_QTABLE_BASE,
				ctx->hw.h264d.priv_tbl_buf_dma);

	regs_write_lists(regs, dec_param->ref_pic_list_p0,
		dec_param->ref_pic_list_b0, dec_param->ref_pic_list_b1);

	/* Start the hardware. */
	rk3288_vpu_decode(ctx->dev, regs);
}
