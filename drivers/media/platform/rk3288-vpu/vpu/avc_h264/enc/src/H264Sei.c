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
-- Description : H.264 SEI Messages.
--
------------------------------------------------------------------------------
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#include "../include/H264Sei.h"
#include "../include/H264PutBits.h"
#include "../include/H264NalUnit.h"
#include "../include/enccommon.h"

#define SEI_BUFFERING_PERIOD        0
#define SEI_PIC_TIMING              1
#define SEI_FILLER_PAYLOAD          3
#define SEI_USER_DATA_UNREGISTERED  5

/*----------------------------------------------------------------------------
  H264_init_sei()
-----------------------------------------------------------------------------*/
void _h264_init_sei(struct sei_s *sei, enum true_e byte_stream,
	u32 hrd, u32 time_scale, u32 nuit)
{
	ASSERT(sei != NULL);

	sei->byte_stream = byte_stream;
	sei->hrd = hrd;
	sei->seq_id = 0x0;
	sei->psp = (u32)ENCHW_YES;
	sei->cts = (u32)ENCHW_YES;
	/* sei->icrd = 0; */
	sei->icrd_len = 24;
	/* sei->icrdo = 0; */
	sei->icrdo_len = 24;
	/* sei->crd = 0; */
	sei->crd_len = 24;
	/* sei->dod = 0; */
	sei->dod_len = 24;
	sei->ps = 0;
	sei->cnt_type = 1;
	sei->cdf = 0;
	sei->nframes = 0;
	sei->toffs = 0;

	{
		u32 n = 1;

		while (nuit > (1U << n))
			n++;
		sei->toffs_len = n;
	}

	sei->ts.time_scale = time_scale;
	sei->ts.nuit = nuit;
	sei->ts.time = 0;
	sei->ts.sec = 0;
	sei->ts.min = 0;
	sei->ts.hr = 0;
	sei->ts.fts = (u32)ENCHW_YES;
	sei->ts.secf = (u32)ENCHW_NO;
	sei->ts.minf = (u32)ENCHW_NO;
	sei->ts.hrf = (u32)ENCHW_NO;

	sei->user_data_enabled = (u32)ENCHW_NO;
	sei->user_data_size = 0;
	sei->p_user_data = NULL;
}

/*----------------------------------------------------------------------------
  _h264_update_sei_ts()  calculate new time stamp.
-----------------------------------------------------------------------------*/
void _h264_update_sei_ts(struct sei_s *sei, u32 time_inc)
{
	struct time_stamp_s *ts = &sei->ts;

	ASSERT(sei != NULL);
	time_inc += ts->time;

	while (time_inc >= ts->time_scale) {
		time_inc -= ts->time_scale;
		ts->sec++;
		if (ts->sec == 60) {
			ts->sec = 0;
			ts->min++;
			if (ts->min == 60) {
				ts->min = 0;
				ts->hr++;
				if (ts->hr == 32)
					ts->hr = 0;
			}
		}
	}

	ts->time = time_inc;

	sei->nframes = ts->time / ts->nuit;
	sei->toffs = ts->time - sei->nframes * ts->nuit;

	ts->hrf = (ts->hr != 0);
	ts->minf = ts->hrf || (ts->min != 0);
	ts->secf = ts->minf || (ts->sec != 0);

#ifdef TRACE_PIC_TIMING
	DEBUG_PRINT(("_picture _timing: %02i:%02i:%02i  %6i ticks\n", ts->hr,
		     ts->min, ts->sec, (sei->nframes * ts->nuit + sei->toffs)));
#endif
}

/*----------------------------------------------------------------------------
  H264_filler_sei()  filler payload SEI message. requested filler payload size
  could be huge. use of temporary stream buffer is not needed, because size is
  know.
-----------------------------------------------------------------------------*/
void _h264_filler_sei(struct stream_s *sp, struct sei_s *sei, s32 cnt)
{
	s32 i = cnt;

	ASSERT(sp != NULL && sei != NULL);

	_h264_nal_unit_hdr(sp, 0, SEI, sei->byte_stream);

	_h264_nal_bits(sp, SEI_FILLER_PAYLOAD, 8);
	COMMENT("last_payload_type_byte");

	while (cnt >= 255) {
		_h264_nal_bits(sp, 0xFF, 0x8);
		COMMENT("ff_byte");
		cnt -= 255;
	}
	_h264_nal_bits(sp, cnt, 8);
	COMMENT("last_payload_size_byte");

	for (; i > 0; i--) {
		_h264_nal_bits(sp, 0xFF, 8);
		COMMENT("filler ff_byte");
	}
	_h264_rbsp_trailing_bits(sp);
}

/*----------------------------------------------------------------------------
  H264_buffering_sei()  _buffering period SEI message.
-----------------------------------------------------------------------------*/
void _h264_buffering_sei(struct stream_s *sp, struct sei_s *sei)
{
	u8 *p_payload_size_pos;
	u32 start_byte_cnt;

	ASSERT(sei != NULL);

	if (sei->hrd == ENCHW_NO)
		return;

	_h264_nal_bits(sp, SEI_BUFFERING_PERIOD, 8);
	COMMENT("last_payload_type_byte");

	p_payload_size_pos = sp->stream;

	/* this will be updated after we know exact payload size */
	_h264_nal_bits(sp, 0xFF, 8);
	COMMENT("last_payload_size_byte");

	start_byte_cnt = sp->byte_cnt;
	/* count emul_3_byte for this payload */
	sp->emul_cnt = 0;

	_h264_exp_golomb_unsigned(sp, sei->seq_id);
	COMMENT("seq_parameter_set_id");

	_h264_nal_bits(sp, sei->icrd, sei->icrd_len);
	COMMENT("initial_cpb_removal_delay");

	_h264_nal_bits(sp, sei->icrdo, sei->icrdo_len);
	COMMENT("initial_cpb_removal_delay_offset");

	if (sp->buffered_bits)
		_h264_rbsp_trailing_bits(sp);

	{
		u32 payload_size;

		payload_size = sp->byte_cnt - start_byte_cnt - sp->emul_cnt;
		*p_payload_size_pos = payload_size;
	}

	/* reset cpb_removal_delay */
	sei->crd = 0;
}

/*----------------------------------------------------------------------------
  _time_stamp()
-----------------------------------------------------------------------------*/
static void _time_stamp(struct stream_s *sp, struct time_stamp_s *ts)
{
	if (ts->fts) {
		_h264_nal_bits(sp, ts->sec, 6);
		COMMENT("seconds_value");
		_h264_nal_bits(sp, ts->min, 6);
		COMMENT("minutes_value");
		_h264_nal_bits(sp, ts->hr, 5);
		COMMENT("hours_value");
	} else {
		_h264_nal_bits(sp, ts->secf, 1);
		COMMENT("seconds_flag");
		if (ts->secf) {
			_h264_nal_bits(sp, ts->sec, 6);
			COMMENT("seconds_value");
			_h264_nal_bits(sp, ts->minf, 1);
			COMMENT("minutes_flag");
			if (ts->minf) {
				_h264_nal_bits(sp, ts->min, 6);
				COMMENT("minutes_value");
				_h264_nal_bits(sp, ts->hrf, 1);
				COMMENT("hours_flag");
				if (ts->hrf) {
					_h264_nal_bits(sp, ts->hr, 5);
					COMMENT("hours_value");
				}
			}
		}
	}
}

/*----------------------------------------------------------------------------
  H264_pic_timing_sei()  picture timing SEI message.
-----------------------------------------------------------------------------*/
void _h264_pic_timing_sei(struct stream_s *sp, struct sei_s *sei)
{
	u8 *p_payload_size_pos;
	u32 start_byte_cnt;

	ASSERT(sei != NULL);

	_h264_nal_bits(sp, SEI_PIC_TIMING, 8);
	COMMENT("last_payload_type_byte");

	p_payload_size_pos = sp->stream;

	/* this will be updated after we know exact payload size */
	_h264_nal_bits(sp, 0xFF, 8);
	COMMENT("last_payload_size_byte");

	start_byte_cnt = sp->byte_cnt;
	/* count emul_3_byte for this payload */
	sp->emul_cnt = 0;

	if (sei->hrd) {
		_h264_nal_bits(sp, sei->crd, sei->crd_len);
		COMMENT("cpb_removal_delay");
		_h264_nal_bits(sp, sei->dod, sei->dod_len);
		COMMENT("dpb_output_delay");
	}

	if (sei->psp) {
		_h264_nal_bits(sp, sei->ps, 4);
		COMMENT("pic_struct");
		_h264_nal_bits(sp, sei->cts, 1);
		COMMENT("clock_timestamp_flag");
		if (sei->cts) {
			_h264_nal_bits(sp, 0, 2);
			COMMENT("ct_type");
			_h264_nal_bits(sp, 0, 1);
			COMMENT("nuit_field_based_flag");
			_h264_nal_bits(sp, sei->cnt_type, 5);
			COMMENT("counting_type");
			_h264_nal_bits(sp, sei->ts.fts, 1);
			COMMENT("full_timestamp_flag");
			_h264_nal_bits(sp, 0, 1);
			COMMENT("discontinuity_flag");
			_h264_nal_bits(sp, sei->cdf, 1);
			COMMENT("cnt_dropped_flag");
			_h264_nal_bits(sp, sei->nframes, 8);
			COMMENT("n_frames");
			_time_stamp(sp, &sei->ts);
			if (sei->toffs_len > 0) {
				_h264_nal_bits(sp, sei->toffs, sei->toffs_len);
				COMMENT("time_offset");
			}
		}
	}

	if (sp->buffered_bits)
		_h264_rbsp_trailing_bits(sp);

	{
		u32 payload_size;

		payload_size = sp->byte_cnt - start_byte_cnt - sp->emul_cnt;
		*p_payload_size_pos = payload_size;
	}
}

/*----------------------------------------------------------------------------
  H264_user_data_unreg_sei()  _user data unregistered SEI message.
-----------------------------------------------------------------------------*/
void _h264_user_data_unreg_sei(struct stream_s *sp, struct sei_s *sei)
{
	u32 i, cnt;
	const u8 *p_user_data;
	ASSERT(sei != NULL);
	ASSERT(sei->p_user_data != NULL);
	ASSERT(sei->user_data_size >= 16);

	p_user_data = sei->p_user_data;
	cnt = sei->user_data_size;
	if (sei->user_data_enabled == ENCHW_NO)
		return;

	_h264_nal_bits(sp, SEI_USER_DATA_UNREGISTERED, 8);
	COMMENT("last_payload_type_byte");

	while (cnt >= 255) {
		_h264_nal_bits(sp, 0xFF, 0x8);
		COMMENT("ff_byte");
		cnt -= 255;
	}

	_h264_nal_bits(sp, cnt, 8);
	COMMENT("last_payload_size_byte");

	/* _write uuid */
	for (i = 0; i < 16; i++) {
		_h264_nal_bits(sp, p_user_data[i], 8);
		COMMENT("uuid_iso_iec_11578_byte");
	}

	/* _write payload */
	for (i = 16; i < sei->user_data_size; i++) {
		_h264_nal_bits(sp, p_user_data[i], 8);
		COMMENT("user_data_payload_byte");
	}
}
