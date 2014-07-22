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
--  Abstract  :   VP8 stream headers
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/vp8header.h"
#include "../include/vp8entropy.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/
static void _segmentation(struct vp8buffer *buffer, struct sps *sps,
	struct ppss *ppss, struct entropy *entropy, struct mbs *mbs);
static void _filter_level_delta(struct vp8buffer *buffer, struct sps *sps);

/*----------------------------------------------------------------------------
	_frame_header
-----------------------------------------------------------------------------*/
void _vp8_frame_header(struct vp8_instance_s *container)
{
	struct ref_pic *cur_pic = container->pic_buffer.cur_pic;
	struct ref_pic *ref_pic_list = container->pic_buffer.ref_pic_list;
	struct entropy *entropy = container->entropy;
	struct sps *sps = &container->sps;	/* sequence container */
	struct pps *pps = container->ppss.pps;
	struct vp8buffer *buffer = &container->buffer[1];

	/* color space and pixel _type (_key frames only) */
	if (cur_pic->i_frame) {
		_vp8_put_lit(buffer, sps->color_type, 1);
		COMMENT("frame header, buffer 1, color space type");

		_vp8_put_lit(buffer, sps->clamp_type, 1);
		COMMENT("frame header, buffer 1, clamping type");
	}

	/* segmentation */
	_vp8_put_lit(buffer, pps->segment_enabled, 1);
	COMMENT("frame header, buffer 1, segmentation flag");
	if (pps->segment_enabled) {
		_segmentation(buffer, &container->sps, &container->ppss,
			      entropy, &container->mbs);
	}

	_vp8_put_lit(buffer, sps->filter_type, 1);
	COMMENT("frame header, buffer 1, filter type");

	_vp8_put_lit(buffer, sps->filter_level, 6);
	COMMENT("frame header, buffer 1, filter level");

	_vp8_put_lit(buffer, sps->filter_sharpness, 3);
	COMMENT("frame header, buffer 1, filter sharpness level");

	/* loop filter adjustments */
	_vp8_put_lit(buffer, sps->filter_delta_enable, 1);
	COMMENT("frame header, buffer 1, loop filter adjustments");
	if (sps->filter_delta_enable) {
		/* filter level delta references reset by key frame */
		if (cur_pic->i_frame) {
			memset(sps->old_ref_delta, 0, sizeof(sps->ref_delta));
			memset(sps->old_mode_delta, 0,
			       sizeof(sps->mode_delta));
		}
		_filter_level_delta(buffer, sps);
	}

	_vp8_put_lit(buffer, sps->dct_partitions, 2);
	COMMENT("frame header, buffer 1, token partition");

	_vp8_put_lit(buffer, container->rate_control.qp_hdr, 7);
	COMMENT("frame header, buffer 1, _yac_qi quantizer index");

	/* TODO: delta quantization index */
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, _ydc_delta flag");
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, _y2dc_delta flag");
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, _y2ac_delta flag");
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, U_vdc_delta flag");
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, U_vac_delta flag");

	/* update grf and arf buffers and sing bias, see decodframe.c 863.
	 * TODO swaping arg->grf and grf->arf in the same time is not working
	 * because of bug in the libvpx? */
	if (!cur_pic->i_frame) {
		/* input picture after reconstruction is set to new grf/arf */
		_vp8_put_lit(buffer, cur_pic->grf, 1);	/* grf refresh */
		COMMENT("frame header, buffer 1, grf refresh");
		_vp8_put_lit(buffer, cur_pic->arf, 1);	/* arf refresh */
		COMMENT("frame header, buffer 1, arf refresh");

		if (!cur_pic->grf) {
			if (ref_pic_list[0].grf) {
				_vp8_put_lit(buffer, 1, 2);/* ipf -> grf */
				COMMENT("frame header, buffer 1, ipf -> grf");
			} else if (ref_pic_list[2].grf) {
				_vp8_put_lit(buffer, 2, 2);/* arf -> grf */
				COMMENT("frame header, buffer 1, arf -> grf");
			} else {
				_vp8_put_lit(buffer, 0, 2);/* not updated */
				COMMENT("frame header, buffer 1, no update");
			}
		}

		if (!cur_pic->arf) {
			if (ref_pic_list[0].arf) {
				_vp8_put_lit(buffer, 1, 2);/* _ipf -> arf */
				COMMENT("frame header, buffer 1, ipf -> arf");
			} else if (ref_pic_list[1].arf) {
				_vp8_put_lit(buffer, 2, 2);/* _grf -> arf */
				COMMENT("frame header, buffer 1, grf -> arf");
			} else {
				_vp8_put_lit(buffer, 0, 2);/* not updated */
				COMMENT("frame header, buffer 1, no update");
			}
		}

		/* _sing bias. TODO adaptive sing bias. */
		_vp8_put_lit(buffer, sps->sing_bias[1], 1);/* _grf */
		COMMENT("frame header, buffer 1, grf sign bias");
		_vp8_put_lit(buffer, sps->sing_bias[2], 1);/* _arf */
		COMMENT("frame header, buffer 1, arf sign bias");
	}

	/* refresh_entropy_probs, if 0 -> put default proabilities. if 1
	 * use previous frame probabilities */
	_vp8_put_lit(buffer, sps->refresh_entropy, 1);
	COMMENT("frame header, buffer 1, _refresh entropy probs flag");

	/* refresh_last_frame flag. note that key frame always updates ipf */
	if (!cur_pic->i_frame) {
		_vp8_put_lit(buffer, cur_pic->ipf, 1);
		COMMENT("frame header, buffer 1, ipf refresh last frame flag");
	}

	/* coeff probabilities, TODO: real updates */
	_coeff_prob(buffer, entropy->coeff_prob, entropy->old_coeff_prob);

	/*  mb_no_coeff_skip . _this flag indicates at the frame level if
	 *  skipping of macroblocks with no non-zero coefficients is enabled.
	 *  _if it is set to 0 then prob_skip_false is not read and
	 *  mb_skip_coeff is forced to 0 for all macroblocks (see sections 11.1
	 *  and 12.1). TODO  */
	_vp8_put_lit(buffer, 1, 1);
	COMMENT("frame header, buffer 1, mb no coeff skip");
	/* probability used for decoding no_coeff flag, depens above
	   flag TODO */
	_vp8_put_lit(buffer, entropy->skip_false_prob, 8);
	COMMENT("frame header, buffer 1, skip false prob");

	if (cur_pic->i_frame)
		return;

	/* _the rest are inter frame only */

	/* _macroblock is intra predicted probability */
	_vp8_put_lit(buffer, entropy->intra_prob, 8);
	COMMENT("frame header, buffer 1, intra prob");

	/* _inter is predicted from immediately previous frame probability */
	_vp8_put_lit(buffer, entropy->last_prob, 8);
	COMMENT("frame header, buffer 1, last prob");

	/* _inter is predicted from golden frame probability */
	_vp8_put_lit(buffer, entropy->gf_prob, 8);
	COMMENT("frame header, buffer 1, gf prob");

	/* _intra mode probability updates not supported yet TODO */
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, intra mode prob update");

	/* _intra chroma probability updates not supported yet TODO */
	_vp8_put_lit(buffer, 0, 1);
	COMMENT("frame header, buffer 1, intra chroma prob update");

	/* motion vector probability update not supported yet TOTO
	   real updates */
	_mv_prob(buffer, entropy->mv_prob, entropy->old_mv_prob);
}

void _vp8_frame_tag(struct vp8_instance_s *container)
{
	struct pic_buffer *pic_buffer = &container->pic_buffer;
	struct ref_pic *cur_pic = pic_buffer->cur_pic;
	struct sps *sps = &container->sps;	/* sequence container */
	struct vp8buffer *buffer = &container->buffer[0];/* frame tag buffer */
	s32 tmp;

	/* frame tag contains (lsb first):
	 * 1. A 1-bit frame type (0 for key frames, 1 for inter frames)
	 * 2. A 3-bit version number (0 - 3 are defined as 4 different profiles
	 * 3. A 1-bit show_frame flag (1 when current frame is display)
	 * 4. A 19-bit size of the first data partition in bytes
	 * note that frame tag is written to the stream in little endian mode*/

	tmp = ((container->buffer[1].byte_cnt) << 5) |
	    ((cur_pic->show ? 1 : 0) << 4) |
	    (container->sps.profile << 1) | (cur_pic->i_frame ? 0 : 1);

	/* _note that frame tag is written _really_ literal to buffer, don't use
	 * VP8_put_lit() use VP8_put_bit() instead */

	_vp8_put_byte(buffer, tmp & 0xff);
	COMMENT("_frame tag, buffer 0, _the first byte");

	_vp8_put_byte(buffer, (tmp >> 8) & 0xff);
	COMMENT("_frame tag, buffer 0, _the second byte");

	_vp8_put_byte(buffer, (tmp >> 16) & 0xff);
	COMMENT("_frame tag, buffer 0, _the third byte");

	if (!cur_pic->i_frame)
		return;

	/* _for key frames this is followed by a further 7 bytes of uncompressed
	 * data as follows */
	_vp8_put_byte(buffer, 0x9d);
	COMMENT("_frame tag, buffer 0, next byte");
	_vp8_put_byte(buffer, 0x01);
	COMMENT("_frame tag, buffer 0, next byte");
	_vp8_put_byte(buffer, 0x2a);
	COMMENT("_frame tag, buffer 0, next byte");

	tmp = sps->pic_width_in_pixel | (sps->horizontal_scaling << 14);
	_vp8_put_byte(buffer, tmp & 0xff);
	COMMENT("_frame tag, buffer 0, next byte");
	_vp8_put_byte(buffer, tmp >> 8);
	COMMENT("_frame tag, buffer 0, next byte");

	tmp = sps->pic_height_in_pixel | (sps->vertical_scaling << 14);
	_vp8_put_byte(buffer, tmp & 0xff);
	COMMENT("_frame tag, buffer 0, next byte");
	_vp8_put_byte(buffer, tmp >> 8);
	COMMENT("_frame tag, buffer 0, next byte");
}

/*----------------------------------------------------------------------------
	data_partition_sizes. _in this implementation data partition sizes are
	written directly in the end of buffer[1].
-----------------------------------------------------------------------------*/
void _vp8_data_partition_sizes(struct vp8_instance_s *container)
{
	struct sps *sps = &container->sps;	/* sequence container */
	struct vp8buffer *buffer = container->buffer;	/* data buffers */
	s32 i, tmp;

	/* _no data partitioning */
	if (!sps->dct_partitions)
		return;

	for (i = 2; i < sps->partition_cnt - 1; i++) {
		tmp = buffer[i].data - buffer[i].p_data;
		_vp8_put_byte(&buffer[1], tmp & 0xff);
		_vp8_put_byte(&buffer[1], (tmp >> 8) & 0xff);
		_vp8_put_byte(&buffer[1], (tmp >> 16) & 0xff);
	}
}

void _segmentation(struct vp8buffer *buffer, struct sps *sps, struct ppss *ppss,
		   struct entropy *entropy, struct mbs *mbs)
{
	struct pps *pps = ppss->pps;
	struct sgm *sgm = &ppss->pps->sgm;	/* new segmentation data */
	s32 i, tmp;
	bool data_modified = false;

	/* do we need to updata segmentation data */
	if (memcmp(ppss->qp_sgm, pps->qp_sgm, sizeof(ppss->qp_sgm)))
		data_modified = true;

	if (memcmp(ppss->level_sgm, pps->level_sgm, sizeof(ppss->level_sgm)))
		data_modified = true;

	/* update segmentation map only if there are no previous map or
	 *previous map differs or previous frame did not use segmentation at
	 *all. note also that API set map_modified=true if user changes
	 *segmentation map */
	if (!ppss->prev_pps)
		sgm->map_modified = true;

	COMMENT("frm hdr, buffer1, segmentation map modified");
	_vp8_put_lit(buffer, sgm->map_modified, 1);
	COMMENT("frm hdr, buffer1, segmentation data modified");
	_vp8_put_lit(buffer, data_modified, 1);

	if (data_modified) {
		COMMENT("frame hdr, buffer1, segmentation data abs");
		/* ABS=1 vs. _deltas=0 */
		_vp8_put_lit(buffer, 1, 1);

		for (i = 0; i < SGM_CNT; i++) {
			tmp = pps->qp_sgm[i];
			_vp8_put_lit(buffer, 1, 1);
			_vp8_put_lit(buffer, ABS(tmp), 7);
			_vp8_put_lit(buffer, tmp < 0, 1);
		}

		for (i = 0; i < SGM_CNT; i++) {
			tmp = pps->level_sgm[i];
			_vp8_put_lit(buffer, 1, 1);
			_vp8_put_lit(buffer, ABS(tmp), 6);
			_vp8_put_lit(buffer, tmp < 0, 1);
		}
	}

	/* segmentation map probabilities */
	if (sgm->map_modified) {
		s32 sum1 = sgm->id_cnt[0] + sgm->id_cnt[1];
		s32 sum2 = sgm->id_cnt[2] + sgm->id_cnt[3];

		ASSERT(sum1);
		ASSERT(sum2);

		tmp = 255 * sum1 / (sum1 + sum2);
		entropy->segment_prob[0] = CLIP3(tmp, 1, 255);

		tmp = sum1 ? 255 * sgm->id_cnt[0] / sum1 : 255;
		entropy->segment_prob[1] = CLIP3(tmp, 1, 255);

		tmp = sum2 ? 255 * sgm->id_cnt[2] / sum2 : 255;
		entropy->segment_prob[2] = CLIP3(tmp, 1, 255);

		for (i = 0; i < 3; i++) {
			if (sgm->id_cnt[i] != 0) {
				COMMENT("frm hdr, buffer1, segment prob");
				_vp8_put_lit(buffer, 1, 1);
				_vp8_put_lit(buffer, entropy->segment_prob[i],
					     8);
			} else {
				COMMENT("frm hdr, buffer1, no segment prob");
				_vp8_put_lit(buffer, 0, 1);
			}
		}
	}

	/* this point new segmentation data is written to the stream, save new
	 *values because they are reference values of next frame */
	memcpy(ppss->qp_sgm, pps->qp_sgm, sizeof(ppss->qp_sgm));
	memcpy(ppss->level_sgm, pps->level_sgm, sizeof(ppss->level_sgm));
}

void _filter_level_delta(struct vp8buffer *buffer, struct sps *sps)
{
	s32 i, tmp;
	s32 mode_update[4];
	s32 ref_update[4];
	bool update = false;

	/* find out what delta values are changed */
	for (i = 0; i < 4; i++) {
		mode_update[i] = sps->mode_delta[i] != sps->old_mode_delta[i];
		ref_update[i] = sps->ref_delta[i] != sps->old_ref_delta[i];
		if (mode_update[i] || ref_update[i])
			update = true;
	}

	/* with error resilient mode update the level
	   values for every frame. */
	if (!sps->refresh_entropy)
		update = true;

	/* _do the deltas need to be updated */
	_vp8_put_lit(buffer, update, 1);
	if (!update)
		return;

	/* _reference frame mode based deltas */
	for (i = 0; i < 4; i++) {
		_vp8_put_lit(buffer, ref_update[i], 1);
		if (ref_update[i]) {
			tmp = sps->ref_delta[i];
			_vp8_put_lit(buffer, ABS(tmp), 6);	/* delta */
			_vp8_put_lit(buffer, tmp < 0, 1);	/* sign */
		}
	}

	/* _macroblock mode based deltas */
	for (i = 0; i < 4; i++) {
		_vp8_put_lit(buffer, mode_update[i], 1);
		if (mode_update[i]) {
			tmp = sps->mode_delta[i];
			_vp8_put_lit(buffer, ABS(tmp), 6);	/* delta */
			_vp8_put_lit(buffer, tmp < 0, 1);	/* sign */
		}
	}

	/* _store the new values as reference for next frame */
	memcpy(sps->old_ref_delta, sps->ref_delta, sizeof(sps->ref_delta));
	memcpy(sps->old_mode_delta, sps->mode_delta, sizeof(sps->mode_delta));
}
