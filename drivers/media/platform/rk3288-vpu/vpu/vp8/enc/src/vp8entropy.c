/*-----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--         only as expressly authorized by a licensing agreement from        --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--      In the event of publication, the following notice is applicable:     --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--         The entire notice above must be reproduced on all copies.         --
--                                                                           --
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Include headers
-----------------------------------------------------------------------------*/
#include "../include/vp8entropy.h"
#include "../include/vp8entropytable.h"
#include "../include/vp8macroblocktools.h"
#include "../include/enccommon.h"
#include "../include/ewl.h"

/*----------------------------------------------------------------------------
	External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/

/* Approximate bit cost of bin at given probability prob */
#define COST_BOOL(prob, bin)		\
		((bin) ? vp8_prob_cost[255 - (prob)] : vp8_prob_cost[prob])

enum {
	MAX_BAND = 7,
	MAX_CTX = 3,
};

/*----------------------------------------------------------------------------
	_local function prototypes
-----------------------------------------------------------------------------*/
static s32 _cost_tree(struct tree const *tree, s32 *prob);
static void _update_entropy(struct vp8_instance_s *inst);

/*----------------------------------------------------------------------------
	_enc_swap_endianess
-----------------------------------------------------------------------------*/
void _enc_swap_endianess(u32 *buf, u32 size_bytes)
{
#if (ENCH1_OUTPUT_SWAP_8 == 1)
	u32 i = 0;
	s32 words = size_bytes / 4;

	ASSERT((size_bytes % 8) == 0);

	while (words > 0) {
		u32 val = buf[i];
		u32 tmp = 0;

		tmp |= (val & 0xFF) << 24;
		tmp |= (val & 0xFF00) << 8;
		tmp |= (val & 0xFF0000) >> 8;
		tmp |= (val & 0xFF000000) >> 24;

#if (ENCH1_OUTPUT_SWAP_32 == 1)	/* need this for 64-bit HW */
		{
			u32 val2 = buf[i + 1];
			u32 tmp2 = 0;

			tmp2 |= (val2 & 0xFF) << 24;
			tmp2 |= (val2 & 0xFF00) << 8;
			tmp2 |= (val2 & 0xFF0000) >> 8;
			tmp2 |= (val2 & 0xFF000000) >> 24;

			buf[i] = tmp2;
			words--;
			i++;
		}
#endif
		buf[i] = tmp;
		words--;
		i++;
	}
#endif
}

/*----------------------------------------------------------------------------
	_init_entropy
-----------------------------------------------------------------------------*/
void _init_entropy(struct vp8_instance_s *inst)
{
	struct entropy *entropy = inst->entropy;

	ASSERT(sizeof(default_coeff_prob) == sizeof(entropy->coeff_prob));
	ASSERT(sizeof(default_coeff_prob) == sizeof(coeff_update_prob));
	ASSERT(sizeof(default_mv_prob) == sizeof(mv_update_prob));
	ASSERT(sizeof(default_mv_prob) == sizeof(entropy->mv_prob));

	_update_entropy(inst);

	/* _default propability */
	/*entropy->skip_false_prob =
	  default_skip_false_prob[inst->rate_control.qp_hdr]; */
	/*entropy->intra_prob = 63; *//* _stetson-_harrison method TODO */
	entropy->last_prob = 255;	/* _stetson-_harrison method TODO */
	entropy->gf_prob = 128;	/* _stetson-_harrison method TODO */
	memcpy(entropy->_ymode_prob, _ymode_prob, sizeof(_ymode_prob));
	memcpy(entropy->_u_vmode_prob, _u_vmode_prob, sizeof(_u_vmode_prob));
}

#define CF_TAB	(entropy->coeff_prob)
void _write_entropy_tables(struct vp8_instance_s *inst)
{
	struct entropy *entropy = inst->entropy;
	u8 *table = (u8 *)inst->asic.cabac_ctx.vir_addr;
	s32 i, j, k, l;

	ASSERT(table);

	/* write probability tables to ASIC linear memory, reg + mem */
	memset(table, 0, 56);
	table[0] = entropy->skip_false_prob;
	table[1] = entropy->intra_prob;
	table[2] = entropy->last_prob;
	table[3] = entropy->gf_prob;
	table[4] = entropy->segment_prob[0];
	table[5] = entropy->segment_prob[1];
	table[6] = entropy->segment_prob[2];

	table[8] = entropy->_ymode_prob[0];
	table[9] = entropy->_ymode_prob[1];
	table[10] = entropy->_ymode_prob[2];
	table[11] = entropy->_ymode_prob[3];
	table[12] = entropy->_u_vmode_prob[0];
	table[13] = entropy->_u_vmode_prob[1];
	table[14] = entropy->_u_vmode_prob[2];

	/* MV probabilities x+y: short, sign, size 8-9 */
	table[16] = entropy->mv_prob[1][0];
	table[17] = entropy->mv_prob[0][0];
	table[18] = entropy->mv_prob[1][1];
	table[19] = entropy->mv_prob[0][1];
	table[20] = entropy->mv_prob[1][17];
	table[21] = entropy->mv_prob[1][18];
	table[22] = entropy->mv_prob[0][17];
	table[23] = entropy->mv_prob[0][18];

	/* MV X size */
	for (i = 0; i < 8; i++)
		table[24 + i] = entropy->mv_prob[1][9 + i];

	/* MV Y size */
	for (i = 0; i < 8; i++)
		table[32 + i] = entropy->mv_prob[0][9 + i];

	/* MV X short tree */
	for (i = 0; i < 7; i++)
		table[40 + i] = entropy->mv_prob[1][2 + i];

	/* MV Y short tree */
	for (i = 0; i < 7; i++)
		table[48 + i] = entropy->mv_prob[0][2 + i];

	/* _update the ASIC table when needed. */
	if (entropy->update_coeff_prob_flag) {
		table += 56;
		/* DCT coeff probabilities 0-2, two fields per line. */
		for (i = 0; i < 4; i++)
			for (j = 0; j < 8; j++)
				for (k = 0; k < 3; k++) {
					for (l = 0; l < 3; l++)
						*table++ = CF_TAB[i][j][k][l];
					*table++ = 0;
				}

		/* ASIC second probability table in ext mem.
		 *DCT coeff probabilities 4 5 6 7 8 9 10 3 on each line.
		 *coeff 3 was moved from first table to second so it is last.*/
		for (i = 0; i < 4; i++)
			for (j = 0; j < 8; j++)
				for (k = 0; k < 3; k++) {
					for (l = 4; l < 11; l++)
						*table++ = CF_TAB[i][j][k][l];
					*table++ = CF_TAB[i][j][k][3];
				}
	}

	table = (u8 *)inst->asic.cabac_ctx.vir_addr;
	if (entropy->update_coeff_prob_flag)
		_enc_swap_endianess((u32 *)table, 56 + 8 * 48 + 8 * 96);
	else
		_enc_swap_endianess((u32 *)table, 56);

	vpu_mem_clean(&inst->asic.cabac_ctx);
}

void _init_tree_penalty_tables(struct vp8_instance_s *container)
{
	struct mbs *mbs = &container->mbs;/* macroblock related stuff */
	s32 tmp, i;

	/* _calculate bit cost for each 16x16 mode, uses p-frame probs */
	for (i = DC_PRED; i <= B_PRED; i++) {
		tmp = _cost_tree(_ymode_tree[i], (s32 *)_ymode_prob);
		mbs->intra16_mode_bit_cost[i] = tmp;
	}

	/* _calculate bit cost for each 4x4 mode, uses p-frame probs */
	for (i = B_DC_PRED; i <= B_HU_PRED; i++) {
		tmp = _cost_tree(_bmode_tree[i], (s32 *)_bmode_prob);
		mbs->intra4_mode_bit_cost[i] = tmp;
	}
}

/*----------------------------------------------------------------------------
	_cost_tree returns average bit usage of tree, see _put_tree().
-----------------------------------------------------------------------------*/
s32 _cost_tree(struct tree const *tree, s32 *prob)
{
	s32 value = tree->value;
	s32 number = tree->number;
	s32 const *index = tree->index;
	s32 bit_cost = 0;

	while (number--)
		bit_cost += COST_BOOL(prob[*index++], (value >> number) & 1);

	return bit_cost;
}

/*----------------------------------------------------------------------------
	_cost_mv returns average bit usage of mvd, see _put_mv().
-----------------------------------------------------------------------------*/
s32 _cost_mv(s32 mvd, s32 *mv_prob)
{
	s32 i, tmp, bit_cost = 0;

	/* _luma motion vectors are doubled, see 18.1 in
	   "VP8 data format and decoding guide". */
	ASSERT(!(mvd & 1));
	tmp = ABS(mvd >> 1);

	/* short tree */
	if (tmp < 8) {
		bit_cost += COST_BOOL(mv_prob[0], 0);
		bit_cost += _cost_tree(&mv_tree[tmp], mv_prob + 2);
		if (!tmp)
			return bit_cost;

		/* sign */
		bit_cost += COST_BOOL(mv_prob[1], mvd < 0);
		return bit_cost;
	}

	/* long tree */
	bit_cost += COST_BOOL(mv_prob[0], 1);

	/* _bits 0, 1, 2 */
	for (i = 0; i < 3; i++)
		bit_cost += COST_BOOL(mv_prob[9 + i], (tmp >> i) & 1);

	/* _bits 9, 8, 7, 6, 5, 4 */
	for (i = 9; i > 3; i--)
		bit_cost += COST_BOOL(mv_prob[9 + i], (tmp >> i) & 1);

	/* bit 3: if ABS(mvd) < 8, it is coded with short tree, so if here
	 * ABS(mvd) <= 15, bit 3 must be one (because here we code values
	 * 8,...,15) and is not explicitly coded. */
	if (tmp > 15)
		bit_cost += COST_BOOL(mv_prob[9 + 3], (tmp >> 3) & 1);

	/* sign */
	bit_cost += COST_BOOL(mv_prob[1], mvd < 0);

	return bit_cost;
}

void _coeff_prob(struct vp8buffer *buffer, s32 curr[4][8][3][11],
		 s32 prev[4][8][3][11])
{
	s32 i, j, k, l;
	s32 prob, new, old;

	for (i = 0; i < 4; i++) {
		for (j = 0; j < 8; j++) {
			for (k = 0; k < 3; k++) {
				for (l = 0; l < 11; l++) {
					prob = coeff_update_prob[i][j][k][l];
					old = prev[i][j][k][l];
					new = curr[i][j][k][l];

					if (new == old) {
						_vp8_put_bool(buffer, prob, 0);
						COMMENT("_coeff prob update");
					} else {
						_vp8_put_bool(buffer, prob, 1);
						COMMENT("_coeff prob update");
						_vp8_put_lit(buffer, new, 8);
						COMMENT("_new prob");
					}
				}
			}
		}
	}
}

/*----------------------------------------------------------------------------
	_mv_prob
-----------------------------------------------------------------------------*/
void _mv_prob(struct vp8buffer *buffer, s32 curr[2][19], s32 prev[2][19])
{
	s32 i, j;
	s32 prob, new, old;

	for (i = 0; i < 2; i++) {
		for (j = 0; j < 19; j++) {
			prob = mv_update_prob[i][j];
			old = prev[i][j];
			new = curr[i][j];

			if (new == old) {
				_vp8_put_bool(buffer, prob, 0);
				COMMENT("MV prob update");
			} else {
				_vp8_put_bool(buffer, prob, 1);
				COMMENT("MV prob update");
				_vp8_put_lit(buffer, new >> 1, 7);
				COMMENT("_new prob");
			}
		}
	}
}

/*----------------------------------------------------------------------------
-	updated
-	determine if given probability is to be updated (savings larger than
-	cost of update)
-----------------------------------------------------------------------------*/
u32 update(u32 upd_p, u32 left, u32 right, u32 old_p, u32 new_p, u32 fixed)
{
	s32 u, s;

	/* how much it costs to update a coeff */
	u = (s32) fixed +
	    ((vp8_prob_cost[255 - upd_p] - vp8_prob_cost[upd_p]) >> 8);
	/* bit savings if updated */
	s = ((s32) left *	/* zero branch count */
	     /* diff cost for '0' bin */
	     (vp8_prob_cost[old_p] - vp8_prob_cost[new_p]) + (s32) right *
	     /* one branch count */
	     /* diff cost for '1' bin */
	     (vp8_prob_cost[255 - old_p] - vp8_prob_cost[255 - new_p])) >> 8;

	return s > u;
}

/*----------------------------------------------------------------------------
-	mvprob
-	compute new mv probability
-----------------------------------------------------------------------------*/
u32 mvprob(u32 left, u32 right, u32 old_p)
{
	u32 p;

	if (left + right) {
		p = (left * 255) / (left + right);
		p &= -2;
		if (!p)
			p = 1;
	} else {
		p = old_p;
	}

	return p;
}

/*----------------------------------------------------------------------------
	update_entropy
-----------------------------------------------------------------------------*/
static s32 entropy_offset[] = {
	-1, -1, -1, 0, 1, 2, -1, 3, 4, -1, 5, 6, -1, 7, 8, -1,
	9, 10, -1, 11, 12, 13, 14, 15, -1, 16, 17, -1, 18, 19, -1, 20,
	21, -1, 22, 23, -1, 24, 25, -1, 26, 27, 28, 29, 30, -1, 31, 32,
	-1, 33, 34, -1, 35, 36, -1, 37, 38, -1, 39, 40, -1, 41, 42, 43,
	44, 45, -1, 46, 47, -1, 48, 49, -1, 50, 51, -1, 52, 53, -1, 54,
	55, -1, 56, 57, -1, -1, -1, 58, 59, 60, 61, 62, 63, 64, 65, 66,
	67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82,
	83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98,
	99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112,
	113, 114,
	115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128,
	129, 130,
	131, 132, 133, 134, 135, 136, 137, 138, -1, -1, -1, 139, 140, 141, 142,
	143,
	144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157,
	158, 159,
	160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173,
	174, 175,
	176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189,
	190, 191,
	192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205,
	206, 207,
	208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219
};

void _update_entropy(struct vp8_instance_s *inst)
{
	struct entropy *entropy = inst->entropy;
	s32 i, j, k, l, tmp, ii;
	u16 *p_cnt = (u16 *)inst->asic.prob_count.vir_addr;
	u16 *p_tmp;
	u32 p, left, right, old_p, upd_p;
	u32 type;
	u32 branch_cnt[2];

	/* update the HW prob table only when needed. */
	entropy->update_coeff_prob_flag = 0;

	/* use default propabilities as reference when needed. */
	if (!inst->sps.refresh_entropy || inst->pic_buffer.cur_pic->i_frame) {
		/* only do the copying when something has changed. */
		if (!entropy->default_coeff_prob_flag) {
			memcpy(entropy->coeff_prob, default_coeff_prob,
			       sizeof(default_coeff_prob));
			entropy->update_coeff_prob_flag = 1;
		}
		memcpy(entropy->mv_prob, default_mv_prob,
		       sizeof(default_mv_prob));
		entropy->default_coeff_prob_flag = 1;
	}

	/* store current probs */
	memcpy(entropy->old_coeff_prob, entropy->coeff_prob,
	       sizeof(entropy->coeff_prob));
	if (inst->frame_cnt == 0 || !inst->pic_buffer.last_pic->i_frame)
		memcpy(entropy->old_mv_prob, entropy->mv_prob,
		       sizeof(entropy->mv_prob));

	/* init probs */
	entropy->skip_false_prob =
	    default_skip_false_prob[inst->rate_control.qp_hdr];

	/* do not update on first frame, token/branch counters not
	   valid yet. */
	if (inst->frame_cnt == 0)
		return;

	/* _do not update probabilities for droppable frames. */
	if (!inst->pic_buffer.cur_pic->ipf &&
	    !inst->pic_buffer.cur_pic->grf &&
	    !inst->pic_buffer.cur_pic->arf)
		return;

	/* if previous frame was lost the prob counters are not valid. */
	if (inst->prev_frame_lost)
		return;

#ifdef TRACE_PROBS
	/* trace HW output prob counters into file */
	_enc_trace_probs(p_cnt, ASIC_VP8_PROB_COUNT_SIZE);
#endif

	/* all four block types */
	for (i = 0; i < 4; i++) {
		/* all but last (==7) bands */
		for (j = 0; j < MAX_BAND; j++) {
			/* _all three neighbour contexts */
			for (k = 0; k < MAX_CTX; k++) {
				/* last token of current (type,band,ctx) */
				tmp = i * MAX_BAND * MAX_CTX +
					j * MAX_CTX + k;
				tmp += 2 * 4 * MAX_BAND * MAX_CTX;
				ii = entropy_offset[tmp];

				right = ii >= 0 ? p_cnt[ii] : 0;

				/* first two branch probabilities */
				for (l = 2; l--;) {
					old_p =
					    entropy->coeff_prob[i][j][k][l];
					upd_p = coeff_update_prob[i][j][k][l];

					tmp -= 4 * MAX_BAND * MAX_CTX;
					ii = entropy_offset[tmp];
					left = ii >= 0 ? p_cnt[ii] : 0;
					/* probability of 0 for current
					   branch */
					if (left + right) {
						p = ((left * 256) +
						     ((left + right) >> 1)) /
							(left + right);
						p = (p > 255) ? 255 : p;
					} else {
						p = old_p;
					}

					if (update(upd_p, left,
						   right, old_p, p, 8)) {
						entropy->
						    coeff_prob[i][j][k][l] = p;
						entropy->
						    update_coeff_prob_flag = 1;
					}
					right += left;
				}
			}
		}
	}

	/* _if updating coeff_probs the defaults are no longer in use. */
	if (entropy->update_coeff_prob_flag)
		entropy->default_coeff_prob_flag = 0;

	/* skip prob */
	p_tmp = p_cnt + ASIC_VP8_PROB_COUNT_MODE_OFFSET;
	p = p_tmp[0] * 256 / inst->mb_per_frame;
	entropy->skip_false_prob = CLIP3(256 - (s32) p, 0, 255);

	/* intra prob,, do not update if previous was I frame */
	if (!inst->pic_buffer.last_pic->i_frame) {
		p = p_tmp[1] * 255 / inst->mb_per_frame;
		entropy->intra_prob = CLIP3(p, 0, 255);
	} else {
		entropy->intra_prob = 63;	/* TODO default value */
	}

	/* MV probs shouldn't be updated if previous or current
	   frame is intra */
	if (inst->pic_buffer.last_pic->i_frame ||
	    inst->pic_buffer.cur_pic->i_frame)
		return;

	/* mv probs */
	p_tmp = p_cnt + ASIC_VP8_PROB_COUNT_MV_OFFSET;
	for (i = 0; i < 2; i++) {
		u32 ret;
		/* is short prob */
		left = *p_tmp++;	/* short */
		right = *p_tmp++;	/* long */

		p = mvprob(left, right, entropy->old_mv_prob[i][0]);
		ret = update(mv_update_prob[i][0], left, right,
			     entropy->old_mv_prob[i][0], p, 6);
		if (ret)
			entropy->mv_prob[i][0] = p;

		/* sign prob */
		right += left;	/* total mvs */
		left = *p_tmp++;	/* num positive */
		/* amount of negative vectors =
		   total - positive - zero vectors */
		right -= left - p_tmp[0];

		p = mvprob(left, right, entropy->old_mv_prob[i][1]);
		if (update(mv_update_prob[i][1], left, right,
			   entropy->old_mv_prob[i][1], p, 6))
			entropy->mv_prob[i][1] = p;

		/* short mv probs, branches 2 and 3 (0/1 and 2/3) */
		for (j = 0; j < 2; j++) {
			left = *p_tmp++;
			right = *p_tmp++;
			p = mvprob(left, right, entropy->old_mv_prob[i][4 + j]);
			ret = update(mv_update_prob[i][4 + j], left, right,
				     entropy->old_mv_prob[i][4 + j], p, 6);
			if (ret)
				entropy->mv_prob[i][4 + j] = p;
			branch_cnt[j] = left + right;
		}
		/* short mv probs, branch 1 */
		p = mvprob(branch_cnt[0], branch_cnt[1],
			   entropy->old_mv_prob[i][3]);
		ret = update(mv_update_prob[i][3], branch_cnt[0],
			     branch_cnt[1],
			     entropy->old_mv_prob[i][3], p, 6);
		if (ret)
			entropy->mv_prob[i][3] = p;

		/* store total count for branch 0 computation */
		type = branch_cnt[0] + branch_cnt[1];

		/* short mv probs, branches 5 and 6 (4/5 and 6/7) */
		for (j = 0; j < 2; j++) {
			left = *p_tmp++;
			right = *p_tmp++;
			p = mvprob(left, right, entropy->old_mv_prob[i][7 + j]);
			ret = update(mv_update_prob[i][7 + j], left, right,
				     entropy->old_mv_prob[i][7 + j], p, 6);
			if (ret)
				entropy->mv_prob[i][7 + j] = p;
			branch_cnt[j] = left + right;
		}
		/* short mv probs, branch 4 */
		p = mvprob(branch_cnt[0], branch_cnt[1],
			   entropy->old_mv_prob[i][6]);
		ret = update(mv_update_prob[i][6], branch_cnt[0], branch_cnt[1],
			     entropy->old_mv_prob[i][6], p, 6);
		if (ret)
			entropy->mv_prob[i][6] = p;

		/* short mv probs, branch 0 */
		p = mvprob(type, branch_cnt[0] + branch_cnt[1],
			   entropy->old_mv_prob[i][2]);
		ret = update(mv_update_prob[i][2], type,
			     branch_cnt[0] + branch_cnt[1],
			     entropy->old_mv_prob[i][2], p, 6);
		if (ret)
			entropy->mv_prob[i][2] = p;
	}
}
