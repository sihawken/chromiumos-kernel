/*
* Copyright (C) 2018 BayHub Tech Inc.
*
* This program is free software; you can redistribute it and/or
* modify it under the terms of the GNU General Public License as
* published by the Free Software Foundation; either version 2 of
* the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
*/

/*
*	File Name: hostVenApi.h
*
*	Abstract: This File is used to define interface for BHT host operations
*
*/

bool hostven_dll_input_tuning_init(sd_host_t * host);
bool hostven_fix_output_tuning(sd_host_t * host, byte access_mode);
void hostven_optphaserw(sd_host_t * host, u8 output_opt, u8 input_opt);
void hostven_set_tuning_phase(sd_host_t * host, u32 input_n1, u32 output_n1,  bool off);
void hostven_set_output_tuning_phase(sd_host_t * host, u32 value, bool off);

bool hostven_chk_card_present(sd_host_t * host);

/* init host type and feature */
void host_vendor_feature_init(sd_host_t * host);

bool hostven_chip_type_check(sd_host_t * host);

bool hostven_rtd3_check(sd_host_t * host);
void hostven_pm_mode_cfg(sd_host_t * host, pm_state_t * pm);
u32 hostven_d3_mode_sel(sd_host_t * host, u32 *d3_submode);
void hostven_main_power_ctrl(sd_host_t * host, bool is_keep_on);

void hostven_hw_timer_stop(sd_host_t * host);
void hostven_hw_timer_start(sd_host_t * host, u32 time_ms);
void hostven_set_pml0_requrest(sd_host_t * host, bool enable);