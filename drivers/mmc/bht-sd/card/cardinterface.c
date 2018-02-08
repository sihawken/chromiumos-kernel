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
*	Module Name: cardcommon.c
*
*	Abstract:
*
*		Include card related common functions.
*
*/

/*
*
*	Module Name: cardinterface.c
*
*	Abstract:
*
*		1. Card initialization main entry
*       2. Interface for card operations
*
*/

#include "../include/basic.h"
#include "../include/card.h"
#include "../include/cardapi.h"
#include "cardcommon.h"
#include "../include/hostapi.h"
#include "../include/transhapi.h"
#include "../include/hostvenapi.h"
#include "../include/util.h"
#include "../include/debug.h"
#include "../include/cmdhandler.h"

bool uhs2_thermal_control(sd_card_t * card);
bool sd_thermal_control(sd_card_t * card);
void uhs2_degrade_policy(sd_card_t * card, sd_command_t * sd_cmd);
bool uhs2_sd_error_recovery(sd_card_t * card, sd_command_t * sd_cmd);
void sd_degrade_policy(sd_card_t * card);
void mmc_degrade_policy(sd_card_t * card);
u32 card_get_uhs2_freq(sd_card_t * card);

bool sd_dll_divider(sd_card_t * card, sd_command_t * pcmd);

void emmc_output_tuning_inverse(sd_card_t * card)
{
    if(card->mmc.cur_hs_type == EMMC_MODE_HS200)
    {
        sd_host_t * host = card->host;
        u32 phs = host->output_tuning.auto_phase;
        host->output_tuning.auto_phase = (phs + 6) % 11; /* inverse */
        host_set_output_tuning_phase(host, host->output_tuning.auto_phase);
    }
}

bool emmc_card_output_tuning(sd_card_t * card, u32 target_test_sec)
{
    sd_host_t * host;
    int ii, jj, pattern_i, first_0, dll_i_mod;
    int  dat_cmp, dll_result[16];
    byte test_buf[512], user_sec_buf[512];
    byte  test_buf_read[512];
    u32 dll_i, window_pass_number[16], window_start_adr[16], window_pass_number_max, dll_mod;
    bool ret = FALSE, result = FALSE;
    sd_command_t  sd_cmd;
    u32 cmdflag;
    bool  read_user_data_flag = 0;
    bool write_user_data_flag = 0;
    byte test_patern[6] = { 0x55, 0xaa, 0x00, 0xff, 0xf0, 0x0f };
    host = card->host;

    DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    host->output_tuning.start_block = target_test_sec;
    host->output_tuning.auto_phase_flag = FALSE;
    /* If use read write, Save Current DMA mode */
    host_transfer_init(host, FALSE, TRUE);
    cmdflag = CMD_FLG_RESCHK | CMD_FLG_R1 | CMD_FLG_ADMA_SDMA;

    window_pass_number_max = 0;
    for(dll_i = 0; dll_i < 11; dll_i++) dll_result[dll_i] = TRUE;

    for(dll_i = 0; dll_i < 512; dll_i++)
        test_buf[dll_i] = test_patern[dll_i % 6];
	
    host_cmddat_line_reset(host);
    if(card_check_rw_ready(card, &sd_cmd, 600) != TRUE)
    {
        DbgErr("Error when output_tuning,  card_check_rw_ready fail\n");
        goto exit;
    }
	
    ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD17, host->output_tuning.start_block, (cmdflag), DATA_DIR_IN, user_sec_buf, 512, 500);
    if(ret == FALSE)
    {
        DbgErr("Read user data FAILED when output_tuning\n");
        read_user_data_flag = 0;
        goto exit;

    }
    else
    {
        read_user_data_flag = 1;
    }
	
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, " - DLL Adjust Test %d\n", dll_i);

		if(card->card_present == FALSE)
        {
            DbgErr("Error when output_tuning,  card is removed\n");
            goto exit;
        }

        host_cmddat_line_reset(host);

        host_set_output_tuning_phase(host, dll_i);
		
        ret = emmc_tuning(card, &sd_cmd);
        if(ret == FALSE)
            {
                DbgErr("Error when output_tuning,  sd_tuning fail at phase %d\n", dll_i);
                dll_result[dll_i] = FALSE;
                continue;
            }

        for(pattern_i = 0; pattern_i < 1; pattern_i++)
        {
            ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD24, host->output_tuning.start_block, (cmdflag), DATA_DIR_OUT, test_buf, 512, 500);
            if(ret == FALSE)
            {
                DbgErr("Write data FAILED when output_tuning\n");
                dll_result[dll_i] = FALSE;
                break;
            }
            else
            {
                write_user_data_flag = 1;
            }

            ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD17, host->output_tuning.start_block, (cmdflag), DATA_DIR_IN, test_buf_read, 512, 500);
            if(ret == FALSE)
            {
                DbgErr("Read data FAILED when output_tuning\n");
                dll_result[dll_i] = FALSE;
                break;
            }

            dat_cmp = TRUE;
            for(ii = 0; ii < (1 * 512); ii++)
            {
                if(*(test_buf + ii) != *(test_buf_read + ii))
                {
                    dat_cmp = FALSE;
                    dll_result[dll_i] = FALSE;
                    break;
                }
            }
            if(FALSE == dat_cmp)
                DbgErr("Compare data FAILED at index %d!!!\n", ii);
        }
    }
	
    for(ii = 0; ii < 16; ii++)
    {
        window_pass_number[ii] = 0;
        window_start_adr[ii] = 0;
    }

    first_0 = 0;
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        if(dll_result[dll_i] != TRUE)
        {
            first_0 = dll_i;
            break;
        }
    }

    jj = 0;
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        dll_i_mod = (first_0 + dll_i) % 11;
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL phase [%x] result %d.\n", dll_i_mod, dll_result[dll_i_mod]);
        if(dll_result[dll_i_mod] == TRUE) window_pass_number[jj]++;
        else
        {
            if(window_pass_number[jj] > 0)
            {
                jj++;
            }
        }
        if(window_pass_number[jj] == 1) window_start_adr[jj] = dll_i_mod;
    }

    for(ii = 0; ii < 11; ii++)
    {
        if(window_pass_number_max < window_pass_number[ii])
        {
            window_pass_number_max = window_pass_number[ii];
            jj = ii;
        }
    }

    if(window_pass_number_max == 0)
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL test result: All DLL test FAIL\n");
    else
    {
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL test result: Total	%d DLL test PASS\n", window_pass_number_max);
        window_pass_number_max = window_pass_number_max >> 1;
        dll_mod = window_start_adr[jj] + window_pass_number_max;
        dll_mod = dll_mod % 11;

        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "select DLL phase Number %d \n", dll_mod);
        host->output_tuning.auto_phase = dll_mod;
        host->output_tuning.auto_phase_flag = TRUE;

        result = TRUE;

        host_set_output_tuning_phase(host, host->output_tuning.auto_phase);
        {
            ret = emmc_tuning(card, &sd_cmd);
            if(ret == FALSE)
            {
                DbgErr("Error when output_tuning,  sd_tuning fail\n");
                result = FALSE;
                goto exit;
            }
        }
    }
exit:

    if(write_user_data_flag && read_user_data_flag)
    {
        ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD24, host->output_tuning.start_block, (cmdflag), DATA_DIR_OUT, user_sec_buf, 512, 500);
        if(ret == FALSE)
        {
            DbgErr("Write  user data FAILED when output_tuning\n");
        }
    }

    /* Resorte current DMA mode */
    host_transfer_init(host, card->inf_trans_enable, FALSE);
    if(result == FALSE)
        hostven_set_output_tuning_phase(host, 0, TRUE);
    host_cmddat_line_reset(host);
    host->output_tuning.auto_flag = FALSE;
    DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);

    return result;
}

bool card_output_tuning(sd_card_t * card, sd_command_t * pcmd)
{
    sd_host_t * host = card->host;
    int ii, jj, pattern_i, first_0, dll_i_mod;
    int  dat_cmp, dll_result[16];
    byte test_buf[512];
    byte test_patern[6] = { 0x55, 0xaa, 0x00, 0xff, 0xf0, 0x0f };
    byte  test_buf_read[512];
    u32 dll_i, window_pass_number[16], window_start_adr[16], window_pass_number_max, dll_mod;
    bool ret = FALSE, result = FALSE;
    sd_command_t  sd_cmd;
    u32 cmdflag;

    DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    host->output_tuning.start_block = pcmd->argument;
    host->output_tuning.auto_phase_flag = FALSE;
    host_transfer_init(host, FALSE, TRUE);
    cmdflag = CMD_FLG_RESCHK | CMD_FLG_R1 | CMD_FLG_ADMA_SDMA;
    window_pass_number_max = 0;
    for(dll_i = 0; dll_i < 11; dll_i++) dll_result[dll_i] = TRUE;

    for(dll_i = 0; dll_i < 512; dll_i++)
        test_buf[dll_i] = test_patern[dll_i % 6];

    host_cmddat_line_reset(host);
    if(card_check_rw_ready(card, &sd_cmd, 600) != TRUE)
    {
        DbgErr("Error when output_tuning,  card_check_rw_ready fail\n");
        goto exit;
    }
	
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, " - DLL Adjust Test %d\n", dll_i);
		
        if(card->card_present == FALSE)
        {
            DbgErr("Error when output_tuning,  card is removed\n");
            goto exit;
        }
        host_cmddat_line_reset(host);
        host_set_output_tuning_phase(host, dll_i);
		
        if(card->info.sw_cur_setting.sd_access_mode == SD_FNC_AM_SDR104 ||
                card->info.sw_cur_setting.sd_access_mode == SD_FNC_AM_SDR50)
        {
			ret = sd_tuning(card, &sd_cmd, 150);
            if(ret == FALSE)
            {
                DbgErr("Error when output_tuning,  sd_tuning fail at phase %d\n", dll_i);
                dll_result[dll_i] = FALSE;
                continue;
            }
        }

        for(pattern_i = 0; pattern_i < 1; pattern_i++)
        {

            ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD24, host->output_tuning.start_block, (cmdflag), DATA_DIR_OUT, test_buf, 512, 500);
            if(ret == FALSE)
            {
                DbgErr("Write data FAILED when output_tuning\n");
                dll_result[dll_i] = FALSE;
                break;
            }

            ret = card_send_sdcmd_timeout(card, &sd_cmd, SD_CMD17, host->output_tuning.start_block, (cmdflag), DATA_DIR_IN, test_buf_read, 512, 500);
            if(ret == FALSE)
            {
                DbgErr("Read data FAILED when output_tuning\n");
                dll_result[dll_i] = FALSE;
                break;
            }

            dat_cmp = TRUE;
            for(ii = 0; ii < (1 * 512); ii++)
            {
                if(*(test_buf + ii) != *(test_buf_read + ii))
                {
                    dat_cmp = FALSE;
                    dll_result[dll_i] = FALSE;
                    break;
                }
            }
            if(FALSE == dat_cmp)
                DbgErr("Compare data FAILED at index %d!!!\n", ii);
        }
    }

    for(ii = 0; ii < 16; ii++)
    {
        window_pass_number[ii] = 0;
        window_start_adr[ii] = 0;
    }

    first_0 = 0;
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        if(dll_result[dll_i] != TRUE)
        {
            first_0 = dll_i;
            break;
        }
    }
	
    jj = 0;
    for(dll_i = 0; dll_i < 11; dll_i++)
    {
        dll_i_mod = (first_0 + dll_i) % 11;
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL phase [%x] result %d.\n", dll_i_mod, dll_result[dll_i_mod]);
        if(dll_result[dll_i_mod] == TRUE) window_pass_number[jj]++;
        else
        {
            if(window_pass_number[jj] > 0)
            {
                jj++;
            }
        }
        if(window_pass_number[jj] == 1) window_start_adr[jj] = dll_i_mod;
    }

    for(ii = 0; ii < 11; ii++)
    {
        if(window_pass_number_max < window_pass_number[ii])
        {
            window_pass_number_max = window_pass_number[ii];
            jj = ii;
        }
    }

    if(window_pass_number_max == 0)
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL test result: All DLL test FAIL\n");
    else
    {
        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "DLL test result: Total	%d DLL test PASS\n", window_pass_number_max);
        window_pass_number_max = window_pass_number_max >> 1;
        dll_mod = window_start_adr[jj] + window_pass_number_max;
        dll_mod = dll_mod % 11;

        DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "select DLL phase Number %d \n", dll_mod);
        host->output_tuning.auto_phase = dll_mod;
        host->output_tuning.auto_phase_flag = TRUE;
        result = TRUE;
        host_set_output_tuning_phase(host, host->output_tuning.auto_phase);
        if(card->info.sw_cur_setting.sd_access_mode == SD_FNC_AM_SDR104 ||
                card->info.sw_cur_setting.sd_access_mode == SD_FNC_AM_SDR50)
        {
            ret = sd_tuning(card, &sd_cmd, 150);
            if(ret == FALSE)
            {
                DbgErr("Error when output_tuning,  sd_tuning fail\n");
                result = FALSE;
                goto exit;
            }
        }
    }

exit:

    /* Resorte current DMA mode */
    host_transfer_init(host, card->inf_trans_enable, FALSE);
    if(result == FALSE)
        hostven_set_output_tuning_phase(host, 0, TRUE);
    host_cmddat_line_reset(host);
    host->output_tuning.auto_flag = FALSE;
    DbgInfo(MODULE_SD_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);

    return result;
}

static bool legacy_error_recovery(sd_card_t * card, sd_command_t * pcmd)
{
    bool ret;
    sd_command_t sd_cmd;
    card_info_t * card_info = &(card->info);
    sd_host_t * host = card->host;
    bht_dev_ext_t * pdx = host->pdx;
    cfg_output_tuning_item_t * cfg = &pdx->cfg->feature_item.output_tuning_item;

    DbgInfo(MODULE_LEGACY_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    /* Follow SD Host Spec V4.10 Section 3.10.1 Error Interrupt Recovery flow (Page 179) */
    /* 10 Issue Abort Command */
    card_send_command12(card, &sd_cmd);

    /* Call host api to do host related recovery stage2 */
    ret = host_error_int_recovery_stage2(card->host, sd_cmd.err.legacy_err_reg);

    if(ret == FALSE)
        goto exit;
	
    ret = card_check_rw_ready(card, &sd_cmd, 150);

    if(ret == FALSE)
    {
        DbgErr("Card status is not ready after error recovery");
        goto exit;
    }
	
    if(pcmd != NULL)
    {
        if(pcmd->err.legacy_err_reg & (BIT1 | BIT5))  /* Crc error */
        {
            if(card->host->cfg->feature_item.output_tuning_item.enable == 0)
            {
                if(card->card_type == CARD_SD)
                {
                    ret = sd_tuning(card, &sd_cmd, 0);
                }
                else if(card->card_type == CARD_EMMC)
                {
                    ret = emmc_tuning(card, &sd_cmd);
                }
            }
            else
            {

                if(card->card_type == CARD_SD &&
                        pcmd->data &&
                        pcmd->data->dir == DATA_DIR_OUT &&
                        ((cfg->enable == 1) && (cfg->enable_dll_divider == 1)) &&
                        (card_info->sw_cur_setting.sd_access_mode == SD_FNC_AM_DDR50))
                {
                    ret = sd_dll_divider(card, pcmd);
                    if(ret)
                        goto exit;
                }
                else if(pcmd->data && pcmd->data->dir == DATA_DIR_OUT)
                {
                    if(card->card_type == CARD_SD)
                    {
                        if(hostven_fix_output_tuning(card->host, card_info->sw_cur_setting.sd_access_mode) == FALSE)
                        {
                            ret = card_output_tuning(card, pcmd);
                            if(ret)
                                goto exit;
                        }
                    }
                    if(card->card_type == CARD_EMMC)
                    {

                        emmc_output_tuning_inverse(card);
                        ret = emmc_tuning(card, &sd_cmd);
                        if(ret)
                            goto exit;
                    }
                }
                else if(pcmd->data && pcmd->data->dir == DATA_DIR_IN)
                {
                    if(card->card_type == CARD_SD)
                    {
                        ret = sd_tuning(card, &sd_cmd, 0);
                    }
                    else if(card->card_type == CARD_EMMC)
                    {
                        ret = emmc_tuning(card, &sd_cmd);
                    }
                }
            }
        }
    }
	
exit:
    DbgInfo(MODULE_LEGACY_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}

/*
*
* Fuction Name: card_degrade_policy
*
* Abstract: 
*
*	This Function is used set card degrade flag, if blightway is set, this funcion can 
*	also do card operation which don't need reinit
*
* Input:
*	
*	sd_card_t * card : The Command will send to which  Card
*	sd_command_t * sd_cmd: if the init occurred at init stage this parameter will be null
*
* Return value:
*
*	If the routine succeeds, it must return TRUE, and fill trans_reg_t  part.
*	otherwize reutrn FALSE
*
*/

void card_degrade_policy(sd_card_t * card, sd_command_t * sd_cmd)
{
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    switch(card->card_type)
    {
    case CARD_SD:
        sd_degrade_policy(card);
        break;
    case CARD_UHS2:
        uhs2_degrade_policy(card, sd_cmd);
        break;
    case CARD_EMMC:
    case CARD_MMC:
        mmc_degrade_policy(card);
        break;
    default:
        break;
    }
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

/*
*
* Fuction Name: card_rw_recovery
*
* Abstract: 
*
*	This Function is used to do card rw error recovery
*
* Input:
*
*	sd_card_t * card : The Command will send to which  Card
*	sd_command_t * sd_cmd: if the init occurred at init stage this parameter will be null
*
* Return value:
*
*	If the routine succeeds, it must return TRUE, and fill trans_reg_t  part.
*	otherwize reutrn FALSE
*
*/

static bool card_rw_recovery(sd_card_t * card, sd_command_t * sd_cmd)
{

    if(sd_cmd == NULL)
        return FALSE;

    switch(card->card_type)
    {
    case CARD_EMMC:
    case CARD_MMC:
    case CARD_SD:
        return legacy_error_recovery(card, sd_cmd);
    case CARD_UHS2:
        return uhs2_sd_error_recovery(card, sd_cmd);
    default:
        DbgErr("Error Card no RW error recovery\n");
        break;
    }
	return FALSE;
}

/*
*
* Fuction Name: card_init_infinite
*
* Abstract: 
*
*	This Function is used to determine whehter use infinte or not according to card type
*
* Input:
*
*	sd_card_t * card : The Command will send to which  Card
*	sd_host_t * host
*
* Return value:
*
*	none
*
*/

static void card_init_transfer(sd_card_t * card, sd_host_t * host)
{
    bool autocmd23 = FALSE;
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    card->has_built_inf = FALSE;
    card->last_dir = DATA_DIR_NONE;
    card->last_sect = 0;
	
    if(host->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_inf == FALSE)
    {
        card->inf_trans_enable = FALSE;
        goto next;
    }

    switch(card->card_type)
    {
    case CARD_UHS2:
        card->inf_trans_enable = (byte)host->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_sd40_inf;
        break;
    case CARD_SD:
        card->inf_trans_enable = (byte)host->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_legacy_inf;
        break;
    case CARD_MMC:
        card->inf_trans_enable = (byte)host->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_mmc_inf;
        break;
    case CARD_EMMC:
        card->inf_trans_enable = (byte)host->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_emmc_inf;
        break;
    default:
        card->inf_trans_enable = FALSE;
        break;
    }
next:
    if((CARD_SD == card->card_type) && (card->info.scr.cmd_support & 0x2))
        autocmd23 = TRUE;

    host_transfer_init(host, card->inf_trans_enable, FALSE);
    host_enable_cmd23(host, autocmd23);
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return;
}

/*
*
* Fuction Name: card_switch2_adma
*
* Abstract: 
*
*	call this function to switch to adma2 mode, caller must restore.
*
* Input:
*
*	sd_card_t * card : The Command will send to which  Card
*
*/

bool card_switch2_adma(sd_card_t * card, sd_command_t * sd_cmd)
{
    bool ret = FALSE;
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER | FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    /* stop inf */
    if(card->has_built_inf)
    {
        ret = card_stop_infinite(card, FALSE, sd_cmd); /* need stop  first */
        if(ret == FALSE)
        {
            DbgErr("Stop Inf error for swithc2_adma\n");
            goto exit;
        }
    }

    host_transfer_init(card->host, FALSE, TRUE);
    ret = TRUE;
exit:
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER | FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

/*
*
* Fuction Name: card_degrade_info_init
*
* Abstract:
*
*		 1. init card degrade info
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*		sd_host_t * host
*
* Output:
*
*		None
*
* Return value:
*
*		None
*
*/

static void card_degrade_info_init(sd_card_t * card, sd_host_t * host)
{
    /* 1. Init the target access mode (Legacy mode) to the maximum access mode. */
    card->sw_target_setting.sd_access_mode = (byte)host->cfg->card_item.card_cmd6_set.max_access_mode.value;

    /* 2. Init the target drive strength */
    card->sw_target_setting.sd_drv_type = (byte)host->cfg->card_item.card_cmd6_set.driver_strength_sel.value;

    /* 3. Init the target power limit */
    card->sw_target_setting.sd_power_limit = (byte)host->cfg->card_item.card_cmd6_set.max_power_limit.value;

    card->degrade_uhs2_range = 0;
    card->degrade_uhs2_half = 0;
    card->degrade_uhs2_legacy = 0;
    card->degrade_final = 0;
    card->degrade_freq_level = 0;

    /* below item is used for thremal control   */
    card->thermal_enable = 0;
    card->thermal_uhs2_range = 0;
    card->thermal_uhs2_half_dis = 0,
          card->thermal_uhs2_lpm = 0;
    card->thermal_access_mode = 0;
    card->thermal_power_limit = 0;

    card->continue_init_fail_cnt = 0;
    card->continue_rw_err_cnt = 0;
    card->adma_err_cnt  = 0;
}

/*
*
* Fuction Name: card_stuct_init
*
* Abstract:
*
*		 1. init card control info, such as degrade info
*           2. bind card to host and memset fuction
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*		sd_host_t * host [in] [out]: Point to the sd host structure
*
* Output:
*
*		None
*
* Return value:
*
*		None
*
* Notes:
*
*	Caller: card_init
*
*/

void card_stuct_init(
    bht_dev_ext_t*	pdev_ext
)
{
    sd_card_t * card;
    sd_host_t * host;
	
    /* Support 1 virtual card so far. */
    card = &(pdev_ext->card);

    /* 1. Zero the card structure */
    os_memset(card, 0, sizeof(sd_card_t));

    /* 2. set the host point of card */
    card->host = &(pdev_ext->host);
    host = card->host;

    /* 3. Error Count clear */
    card->adma_err_cnt = 0;
    card->continue_init_fail_cnt = 0;
    card->continue_rw_err_cnt = 0;

    card_degrade_info_init(card, host);
    card->host->output_tuning.auto_phase_flag = FALSE;

    return;
}

/*
  this function is called by card remvoe and enter pm
  this function will only clear software flag
*/

void card_stuct_uinit(sd_card_t * card)
{
    card->initialized_once = FALSE;
    card->card_type = CARD_NONE;
    os_memset(&card->info, 0, sizeof(card->info));
    card->has_built_inf = FALSE;
    card->inf_trans_enable = FALSE;
    card->last_dir = DATA_DIR_NONE;
    card->last_sect = 0;
    os_memset(&card->mmc, 0, sizeof(card->mmc));
    os_memset(&card->uhs2_info, 0, sizeof(card->uhs2_info));
    card->quirk = 0;
    card->quick_init = 0;

    card->adma_err_cnt = 0;
    card->continue_init_fail_cnt = 0;
    card->continue_rw_err_cnt = 0;

    card->state = CARD_STATE_POWEROFF;
    card->write_protected = FALSE;
    card_degrade_info_init(card, card->host);
    card->host->output_tuning.auto_phase_flag = FALSE;
}

static __inline bool uhs2_support(sd_host_t * host)
{
    bool ret = TRUE;
    /* 1. Host do not support UHSII */
    if(!host->uhs2_supp)
    {
        ret = FALSE;
    }

    /* 1 TODO. correct the check condition */
    /* 2. Configuration settings to disable UHSII function */

    if(host->cfg->card_item.sd_card_mode_dis.dis_sd40_card)
    {
        ret = FALSE;
    }
    return ret;
}

static __inline bool emmc_enabled(sd_host_t * host)
{
    /* 1. Configuration settings to disable eMMC function */
    bool ret = FALSE;
    if(host->cfg->card_item.emmc_mode.emmc_enable)
    {
        ret = TRUE;
    }
    return ret;
}

__inline bool mmc_disabled(sd_host_t * host)
{
    /* 1. Configuration settings to disable eMMC function */
    bool ret = FALSE;
    if(host->cfg->card_item.mmc_mode_dis.dis_mmc_func)
        ret = TRUE;
    return ret;
}

static void card_variable_init(sd_card_t * card)
{
    card->info.card_ccs = 0;
    card->info.card_s18a = 0;
    card->info.rca = 0;
    card->info.ddr_flag = 0;
    card->info.io_signal_vol = 0;
    os_memset(&card->info.sw_cur_setting, 0, sizeof(sd_sw_func_t));

    card->uhs2_info.dev_id = 0;
    os_memset(&card->uhs2_info.uhs2_setting, 0, sizeof(uhs2_info_t));
    card->mmc.cur_buswidth = EMMC_1Bit_BUSWIDTH;
    card->mmc.cur_hs_type = 0;
}

/*
*
* Fuction Name: card_init
*
* Abstract:
*
*		 1. Main card initialize entry.
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*		bool quick_init [in]: If it require quick init.
*       int retry_num [in]: Retry number if card init failed.
*
* Output:
*
*		None
*
* Return value:
*
*		Return TRUE if card init successfully, else return FALSE.
*
*/

bool card_init(
    sd_card_t * card,
    int retry_num,
    bool bfullreset)
{
    bool ret = FALSE;
    bool stbl = FALSE;
    sd_host_t * host = card->host;
    void * pdx = host->pdx;
    bool first_init = TRUE;

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(host->pdx == NULL)
    {
        DbgErr("host->pdx should not be NULL\n");
        return FALSE;
    }
    if(host_check_lost(host))
    {
        DbgErr("Host lost at card init start\n");
        return FALSE;
    }
    {
        pci_andl(host, 0x304, 0xffffff00);
        pci_orl(host, 0x304, 0x39);
    }
retry:
    /* add first_init for slow insert card issue:storport issue#30.
       add here as it is main entrace for retry*/
    card->card_present = hostven_chk_card_present(host);  /* update card status */
    if(TRUE == first_init)
        first_init = FALSE;
    else
    {
        cfg_card_retry_delay_t delay_cfg = card->host->cfg->card_item.init_delay;
        /* check card exist? */
        if(card->card_present == FALSE || card->card_chg)
        {
            ret = FALSE;
            goto end;
        }
        if(delay_cfg.en)
        {
            os_mdelay(delay_cfg.delay_ms);
            DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "%s init delay %d ms\n", __FUNCTION__, delay_cfg.delay_ms);
        }
        else
        {
            os_mdelay(200);
            DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "%s init delay %d ms\n", __FUNCTION__, 200);
        }

    }
    /* Do some Host side initialization
       Host SoftReset for All */
    if(bfullreset == FALSE)
        host_init(host);
    card_variable_init(card);

    /* Check eMMC function enabled or not */

    if(emmc_enabled(host))
    {
        hostven_set_pml0_requrest(host, FALSE);
        ret =  emmc_init(card, TRUE);
        goto exit;
    }
	
    if(card_need_get_info(card) == FALSE)
    {
        switch(card->card_type)
        {
        case CARD_EMMC:
        case CARD_MMC:
            goto mmc;
        case CARD_SD:
            goto legacy;
        default:
            break;
        }
    }

    /* Check host and configuration support UHSII or not */
    if((uhs2_support(host))
            && (card->degrade_uhs2_legacy == 0)
            && (card->card_type != CARD_MMC &&  card->card_type != CARD_SD))
    {
        u32 clk_value = card_get_uhs2_freq(card);
        hostven_set_pml0_requrest(host, TRUE);
        host_uhs2_init(host, clk_value, bfullreset);
        ret = host_uhs2_phychk(host, FALSE, &stbl);

        if(ret) /*phy init ok */
        {
            ret = uhs2_card_init(card);
            if(ret)
                goto exit;
            else if(card->card_type == CARD_SDIO)
            {
                ret = FALSE;
                goto end;
            }
        }
        else if(stbl == FALSE)  /*stbl check failed */
        {
            if(card->card_type == CARD_UHS2 && card->degrade_uhs2_legacy)
            {
                card->card_type = CARD_NONE;
                card->quick_init = 0;
                card->degrade_freq_level = 0;
                goto exit; /* If card last stb.l is ok we continue try as UHS2 */
            }
            host_uhs2_clear(host, (bool)host->cfg->card_item.uhs2_card_item.uhs2_setting2.enable_power_off_vdd1);
            goto legacy;
        }
        DbgErr("UHS2 init failed\n");
        goto exit; /* UHS2 init failed case, try again */
    }
legacy:
    card_variable_init(card);
    /* Do SD Legacy card initialization */
    if(card->card_type != CARD_MMC)
    {
        hostven_set_pml0_requrest(host, FALSE);
        ret = sd_legacy_init(card);
        if(card->card_type == CARD_SDIO)
        {
            ret = FALSE;
            goto end;
        }
        if(ret == FALSE)
        {
            DbgErr("Legacy SD Init failed\n");
            goto mmc;
        }
        else
            goto exit;
    }
mmc:
    if((card->card_type != CARD_SD) && (card->card_type != CARD_UHS2))
    {
        if(mmc_disabled(host))
        {
            DbgErr("Registry disable MMC card function!!\n");
            goto exit;
        }
        host_poweroff(host, card->card_type);
        host_init(host);
        card_variable_init(card);
        hostven_set_pml0_requrest(host, FALSE);
        ret = emmc_init(card, FALSE);
    }
exit:
    if(ret == TRUE)
    {
        card_init_transfer(card, host);
        card->initialized_once = TRUE;
        card->state = CARD_STATE_WORKING;
        card->continue_init_fail_cnt = 0;
        if(host_wr_protect_pin(host) || card_wr_protect(card) || host->ven_cap.sw_write_protect)
            card->write_protected = TRUE;
        else
            card->write_protected = FALSE;

        if(card->host->cfg->card_item.quick_init_card.enable_quick_init)
            card->quick_init = 1;
    }
    else
    {
        card->continue_init_fail_cnt++;
        retry_num--;
        if((retry_num == 0) ||
                (card->card_present == FALSE)  ||
                (card->card_type == CARD_ERROR) ||
                (os_thread_is_freeze(pdx)) ||
                host_check_lost(host))
        {
            goto end;
        }
		
        /* Call degarde policy if try_times >= 4 */
        if(card->continue_init_fail_cnt >= CARD_INIT_DEGARDE_TIME)
        {
            card_degrade_policy(card, NULL);
        }

        /* Need power cycle for retry, etc. */
        if(card->card_type == CARD_UHS2)
        {
            if(host->cfg->card_item.uhs2_card_item.uhs2_setting2.enable_full_reset_reinit)
            {
                /* If last time not use fullreset, then use fullreset */
                bfullreset = bfullreset ? FALSE : TRUE;
                if(bfullreset)
                {
                    uhs2_full_reset_card(card);
                    DbgErr("Card Init failed do fullreset retry\n");
                    goto retry;
                }
            }
        }

        host_poweroff(host, CARD_NONE);
        card->state = CARD_STATE_POWEROFF;
        DbgErr("Card Init failed do poweroff retry\n");
        goto retry;
    }

end:
    if(ret == FALSE)
    {
        host_poweroff(host, CARD_NONE);
        card->state = CARD_STATE_POWEROFF;
        if((card->degrade_final) ||
                (card->card_type == CARD_NONE && card->continue_init_fail_cnt >= 10))
        {
            DbgErr("Card finally Init failed\n");
            card->card_type = CARD_ERROR;
        }
        card->quick_init = 0;
    }
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

/*
*
* Fuction Name: card_init_stage2
*
* Abstract:
*
*		 1. Main card initialize entry.
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*		bool quick_init [in]: If it require quick init.
*       int retry_num [in]: Retry number if card init failed.
*
* Output:
*
*		None
*
* Return value:
*
*		Return TRUE if card init successfully, else return FALSE.
*
*/

bool card_init_stage2(sd_card_t * card)
{
    bool ret = FALSE;

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    switch(card->card_type)
    {
    case CARD_SD:
        ret = sd_init_stage2(card);
        /* todo error recovery */
        break;
    case CARD_UHS2:
        ret = uhs2_init_stage2(card);
        break;
    case CARD_MMC:
    case CARD_EMMC:
        ret = emmc_init_stage2(card);
        break;
    default:
        break;
    }

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_INIT, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

/*
*
* Fuction Name: card_power_off
*
* Abstract:
*
*		 This function is used to set card to power off status
*		 Resume from Sleep mode if necessary
*		 Stop Infintie transfer if necessary
*		 Poweroff Card
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*		bool	directly: If true means do card poweroff directly(often use at error case)
*
*/

void card_power_off(sd_card_t * card, bool directly)
{
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Enter %s directy=%d\n", __FUNCTION__, directly);

    if(directly) goto next;

    if(card_resume_sleep(card, FALSE) == FALSE)
        goto next; /* If wake up failed than goto poweroff directly */

    if(card_stop_infinite(card, FALSE, NULL) == FALSE)
        goto next;

next:
    if(card->state != CARD_STATE_POWEROFF)
        host_poweroff(card->host, card->card_type);
    card->state = CARD_STATE_POWEROFF;
    card->has_built_inf = FALSE;
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

/*
*
* Fuction Name: card_thermal_control
*
* Abstract: 
*
*	This Function is used to do card thremal control only for SD and UHS2 card
*
*
* Input:
*	sd_card_t * card
*
* Return value:
*	TRUE: means ok
*	others means error occur, caller need do error recovery
*
* Notes:
*	run in thread context
*
*/

bool card_thermal_control(sd_card_t * card)
{
    bool ret = FALSE;
    DbgInfo(MODULE_ALL_CARD, FEATURE_FUNC_THERMAL, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(card->card_present == FALSE)
        goto exit;

    if(card->card_type == CARD_UHS2)
    {
        ret = uhs2_thermal_control(card);
    }
    else if(card->card_type == CARD_SD)
    {
        ret = sd_thermal_control(card);
    }

exit:
    DbgInfo(MODULE_ALL_CARD, FEATURE_FUNC_THERMAL, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}

bool card_stop_infinite(sd_card_t * card, bool recover, sd_command_t * pcmd)
{
    bool ret = TRUE;
    sd_command_t sd_cmd;
    sd_command_t * cmd = (pcmd == NULL) ? &sd_cmd : pcmd;
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(card->card_present == FALSE || card->has_built_inf == FALSE)
        goto exit;

    ret = card_send_command12(card, cmd);
    if(ret == FALSE && recover)
    {
        DbgErr("Stop Inf failed for cmd12\n");
        ret = card_rw_recovery(card, cmd);
        if(ret == FALSE)
        {
            goto exit;
        }
    }

    if(ret == TRUE)
        ret = card_check_rw_ready(card, cmd, 150);

exit:

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool card_enter_sleep(sd_card_t * card, bool recover, bool deepslp)
{
    bool ret = TRUE;
    sd_command_t  sd_cmd;
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(card->card_type == CARD_UHS2)
    {
        if(deepslp && card->uhs2_info.uhs2_cap.hibernate == 0)
            deepslp = FALSE;
        ret = card_stop_infinite(card, recover, &sd_cmd);
        if(ret == FALSE)
            goto exit;

        ret  = uhs2_enter_dmt(card, &sd_cmd, card->host, deepslp);

        if(ret == TRUE)
        {
            card->state = deepslp ? CARD_STATE_DEEP_SLEEP : CARD_STATE_SLEEP;
        }
    }

exit:
    if(ret == FALSE)
    {
        DbgErr("enter sleep failed\n");
        card_power_off(card, TRUE);
    }

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool card_resume_sleep(sd_card_t * card, bool recover)
{
    bool ret = TRUE;
    bool deepslp = FALSE;
    sd_command_t  sd_cmd;
    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(card->state != CARD_STATE_DEEP_SLEEP && card->state != CARD_STATE_SLEEP)
        goto exit;

    if(card->card_type == CARD_UHS2)
    {
        deepslp = (card->state == CARD_STATE_DEEP_SLEEP) ? TRUE : FALSE;
        ret = uhs2_resume_dmt(card, &sd_cmd, card->host, deepslp);

        if(ret == TRUE)
        {
            card->state = CARD_STATE_WORKING;
        }
    }

exit:
    if(ret == FALSE)
    {
        DbgErr("resume sleep failed\n");
        if(recover) card_power_off(card, TRUE);
    }

    DbgInfo(MODULE_ALL_CARD, FEATURE_CARD_OPS, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool card_piorw_data(sd_card_t * card, u32 sec_addr, u32 sec_cnt, e_data_dir dir, byte * data)
{
    bool ret = FALSE;

    sd_command_t sd_cmd;
    sd_host_t * host = card->host;
    u8	cmd_index = 0;
    u32 cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
    cfg_item_t  *  cfg = NULL;
    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s dir=%d seccnt=0x%08X secaddr=0x%08X \n", __FUNCTION__, dir, sec_cnt, sec_addr);

    X_ASSERT(host != NULL);

    cfg = host->cfg;
    X_ASSERT(cfg != NULL);

    if(data == NULL)
        goto exit;

    if(sec_cnt > 1)
        cmd_flag |= CMD_FLG_MULDATA;
	
    if(cmd_flag & CMD_FLG_MULDATA)
    {
        if(dir == DATA_DIR_OUT) cmd_index = SD_CMD25;
        else cmd_index = SD_CMD18;
    }
    else
    {
        if(dir == DATA_DIR_OUT) cmd_index = SD_CMD24;
        else cmd_index = SD_CMD17;
    }

    cmd_set_auto_cmd_flag(card, &cmd_flag);
    ret = card_send_sdcmd(card, &sd_cmd, cmd_index, sec_addr, cmd_flag, dir, data, sec_cnt * 512);
    /* todo error recovery and cmd13 */
	
exit:
    if(ret == FALSE)
        DbgErr("Card Pio dir=%d seccnt=0x%08X secaddr=0x%08X failed\n", dir, sec_cnt, sec_addr);
    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

static void card_cmd_copy(sd_command_t * dst, sd_command_t * src)
{
    sd_data_t  * data = dst->data;
    os_memcpy(dst, src, sizeof(sd_command_t));
    dst->data = data;
    if(data && src->data)
        os_memcpy(dst->data, src->data, sizeof(sd_data_t));
    else
        src->data = NULL;
}

bool card_dma_rw_data(sd_card_t * card, u32 dma_mode, u32 sec_addr, u32 sec_cnt, e_data_dir dir, byte * data, sg_list_t * sglist, u32 sg_len, sd_command_t * cmd_err)
{
    bool ret = FALSE;

    sd_command_t sd_cmd;
    sd_data_t sd_data;
    sd_host_t * host = card->host;
    u8		cmd_index = 0;
    u32 cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
    cfg_item_t		*  cfg = NULL;
    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s dir=%d seccnt=0x%08X secaddr=0x%08X \n", __FUNCTION__, dir, sec_cnt, sec_addr);

    cfg = host->cfg;

    if(data == NULL && dma_mode != CFG_TRANS_MODE_ADMA2)
    {
        DbgErr("%s argument wrong\n", __FUNCTION__);
        goto end;
    }

    if(sec_cnt > 1)
        cmd_flag |= CMD_FLG_MULDATA;


    if(cmd_flag & CMD_FLG_MULDATA)
    {
        if(dir == DATA_DIR_OUT) cmd_index = SD_CMD25;
        else cmd_index = SD_CMD18;
    }
    else
    {
        if(dir == DATA_DIR_OUT) cmd_index = SD_CMD24;
        else cmd_index = SD_CMD17;
    }

    cmd_set_auto_cmd_flag(card, &cmd_flag);
    /* set dma mode */
    if(CFG_TRANS_MODE_SDMA == dma_mode)
    {
        cmd_flag |= CMD_FLG_SDMA;
        if((card->card_type != CARD_UHS2) &&
                (cmd_flag & CMD_FLG_AUTO23))  /* SDMA don't use auto CMD23 */
        {
            cmd_flag &= ~ CMD_FLG_AUTO23;
            cmd_flag |= CMD_FLG_AUTO12;
        }
    }
    else if(CFG_TRANS_MODE_ADMA2 == dma_mode)
    {
        cmd_flag |= CMD_FLG_ADMA2;
    }
    else
    {
        cmd_flag |= CMD_FLG_ADMA_SDMA;
    }

    os_memset(&sd_data, 0, sizeof(sd_data_t));
    ret = build_dma_ctx(card->host->pdx, &sd_data, cmd_flag, dir, data, sec_cnt * 512, sglist, sg_len);
    if(FALSE == ret)
    {
        DbgErr("build dma ctx failed\n");
        goto end;
    }

    ret = card_send_sdcmd_dma_timeout(card, &sd_cmd, &sd_data, cmd_index, sec_addr, cmd_flag, dir, data, sec_cnt * 512, 0);

    if(ret == FALSE && cmd_err != NULL)
    {
        card_cmd_copy(cmd_err, &sd_cmd);
    }
end:
    if(ret == FALSE)
    {
        DbgErr("Card dma dir=%d seccnt=0x%08X secaddr=0x%08X failed\n", dir, sec_cnt, sec_addr);
    }

    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

/*
	Currently this function is used for dump mode only,
	todo to let it support normal case(Add node2 init code for normal case)
*/
bool card_adma2_rw_inf(sd_card_t * card, u32 sec_addr, u32 sec_cnt, e_data_dir dir,  sg_list_t * sglist, u32 sg_len, sd_command_t * cmd_err)
{
    u32 flg = 0;
    bool ret = FALSE;
    sd_command_t sd_cmd;
    dma_desc_buf_t * pdma = 0;
    bht_dev_ext_t * pdx = card->host->pdx;
    node_t * node = NULL;
    sd_data_t sd_data;
    bool data_26bit_len = pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_26bit_len ? TRUE : FALSE;
    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s dir=%d seccnt=0x%08X secaddr=0x%08X \n", __FUNCTION__, dir, sec_cnt, sec_addr);

    /* Step1 Check can use Infinte or not */
    flg = cmd_can_use_inf(card, dir, sec_addr, sec_cnt);
    if(card->has_built_inf && (flg != CMD_FLG_INF_CON))   /* not continue case stop infinite first */
    {
        ret = card_stop_infinite(card, FALSE, &sd_cmd);
        if(ret == FALSE)
        {
            DbgErr("%s stop infinite failed\n", __FUNCTION__);
            goto exit;
        }
    }

    if(flg == 0)  /* Non Infinte Case */
    {
        ret = card_dma_rw_data(card, CFG_TRANS_MODE_ADMA2, sec_addr, sec_cnt, dir, NULL, sglist, sg_len, cmd_err);
        goto end;
    }

    /* Step2 Build Infinte sd_cmd */
    node = (pdx->dma_api.cur_node != &pdx->dma_api.dma_node) ? &pdx->dma_api.dma_node : &pdx->dma_api.dma_node2;
    os_memset(&sd_cmd, 0, sizeof(sd_command_t));
    pdx->dma_api.cur_node = node;
    if(dir == DATA_DIR_IN)
        sd_cmd.cmd_index = SD_CMD18;
    else
        sd_cmd.cmd_index = SD_CMD25;

    sd_cmd.argument = sec_addr;
    sd_cmd.cmd_flag |= CMD_FLG_R1 | CMD_FLG_RESCHK | CMD_FLG_MULDATA | CMD_FLG_ADMA2 | flg;
    sd_cmd.sd_cmd = 1;

    /* Step3 alloc dma desc buf */
    pdma = node_get_desc_res(node, MAX_ADMA2_TABLE_LEN);
    if(NULL == pdma)
    {
        DbgErr("%s get desc res failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    node->phy_node_buffer.head = *pdma;
    node->phy_node_buffer.end = build_adma2_desc(sglist, sg_len, (byte *)pdma->va,
                                pdma->len, card->host->bit64_enable, data_26bit_len);

    if(NULL == node->phy_node_buffer.end.va)
    {
        DbgErr("%s prepare dma buffer failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    if(flg & CMD_FLG_INF_CON)
        update_adma2_inf_tb(node->phy_node_buffer.end.va, &(pdx->dma_api.adma2_inf_link_addr), &node->phy_node_buffer.head.pa, card->host->bit64_enable);
    else
        update_adma2_inf_tb(node->phy_node_buffer.end.va, &(pdx->dma_api.adma2_inf_link_addr), NULL, card->host->bit64_enable);

    /* Step4 Send Command12*/
    sd_cmd.data = &sd_data;
    sd_cmd.data->data_mng.driver_buff = NULL;
    sd_cmd.data->data_mng.offset =  sd_cmd.data->data_mng.srb_cnt = 0;
    sd_cmd.data->dir = dir;
    sd_cmd.data->data_mng.total_bytess = sec_cnt * SD_BLOCK_LEN;
    sd_cmd.data->data_mng.sys_addr = node->general_desc_tbl.pa;

    cmd_generate_reg(card, &sd_cmd);
    /* 4.issue cmd */
    ret = cmd_execute_sync(card, &sd_cmd, NULL);

exit:
    if(ret == FALSE && cmd_err != NULL)
    {
        card_cmd_copy(cmd_err, &sd_cmd);
    }
end:
    DbgInfo(MODULE_ALL_CARD, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

/*
*
* Fuction Name: card_recovery_flow
*
* Abstract: 
*
*	This Function is used to do card rw error recovery flow
*
* Input:
*	sd_card_t * card : The Command will send to which  Card
*	sd_command_t * sd_cmd: if the init occurred at init stage this parameter will be null
*
* Return value:
*
*	REQ_RESULT_NO_CARD: card not exist or not card
*	REQ_RESULT_ACCESS_ERR: card rw recovery failed
*	REQ_RESULT_OK: no error
*
* Note:
*
*	This function is called in thread context to do RW Error Recovery
*
*/

e_req_result card_recovery_flow(sd_card_t * card,  sd_command_t * sd_cmd)
{
    e_req_result result = REQ_RESULT_ACCESS_ERR;
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM,  "Enter %s\n", __FUNCTION__);

    os_mdelay(50);
    if(card->card_present == FALSE || card->card_chg || host_check_lost(card->host))
    {
        DbgErr("Error Recover for no card\n");
        result =  REQ_RESULT_NO_CARD;
        goto exit;
    }

    card->continue_rw_err_cnt++;
    if(cmd_is_adma_error(sd_cmd))   /* If Adma Error */
    {
        DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM,  "Adma error\n", __FUNCTION__);
        card->adma_err_cnt++;
        if(card->adma_err_cnt >= 3)
        {
            DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM,  "continue adma err>=3\n", __FUNCTION__);
            card_degrade_policy(card, sd_cmd);
            card->continue_rw_err_cnt = 0;
            card->adma_err_cnt = 0;
            card_power_off(card, TRUE);
            if(card_init(card, 1, FALSE) == FALSE)
            {
                if(CARD_ERROR == card->card_type)
                {
                    DbgErr("Adma error recover fatal\n");
                    result = REQ_RESULT_NO_CARD;
                }
                else
                {
                    DbgErr("Adma error recover failed\n");
                    result = REQ_RESULT_ACCESS_ERR;
                }
            }
            else
                result = REQ_RESULT_OK;
            goto exit;
        }
    }

    if(card_rw_recovery(card, sd_cmd) == FALSE)
    {
        card->continue_rw_err_cnt++;
        if(card->continue_rw_err_cnt >= 3)
        {
            DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM,  "continue rw err>=3\n", __FUNCTION__);
            card_degrade_policy(card, sd_cmd);
            card->continue_rw_err_cnt = 0;
            card->adma_err_cnt = 0;
        }

        card_power_off(card, TRUE);
        if(card_init(card, 1, FALSE) == FALSE)
        {
            if(CARD_ERROR == card->card_type)
            {
                DbgErr(" error recover fatal\n");
                result = REQ_RESULT_NO_CARD;
            }
            else
            {
                DbgErr("error recover failed\n");
                result = REQ_RESULT_ACCESS_ERR;
            }
        }
        else
            result = REQ_RESULT_OK;
    }
    else
        result = REQ_RESULT_OK;
exit:
    DbgInfo(MODULE_ALL_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "EXIT %s\n", __FUNCTION__);
    return result;
}

/*
*
* Fuction Name: card_set_blkcnt
*
* Abstract: 
*
*	This Function is used to set card block count
*
*	Input:
*
*		sd_card_t * card : The Command will send to which  Card
*		sd_command_t * sd_cmd: if the init occurred at init stage this parameter will be null
*
* Return value:
*
*	REQ_RESULT_NO_CARD: card not exist or not card
*	REQ_RESULT_ACCESS_ERR: card rw recovery failed
*	REQ_RESULT_OK: no error
*
* Note:
*	This function is called in thread context to do RW Error Recovery
*
*/

bool card_set_blkcnt(sd_card_t * card, sd_command_t * sd_cmd, u32 blkcnt)
{
    bool ret = FALSE;
    DbgInfo(MODULE_LEGACY_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s blkcnt=%d\n", __FUNCTION__, blkcnt);
    ret = card_send_sdcmd(card, sd_cmd, SD_CMD23, blkcnt,
                          CMD_FLG_R1 | CMD_FLG_RESCHK, DATA_DIR_NONE, NULL, 0);
    if(ret == FALSE)
    {
        DbgErr("issue cmd23 failed\n");
    }

    DbgInfo(MODULE_LEGACY_CARD, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);

    return ret;
}

/*
*
* Fuction Name: card_is_poweroff
*
* Abstract: 
*
*	This Function is used to get card power state
*
* Input:
*
*	sd_card_t * card : The target Card
*
* Return value:
*
*	TRUE: card poweroff
*	FALSE: card doesn't poweroff
*
*/

bool card_is_poweroff(sd_card_t * card)
{
    if(card->state == CARD_STATE_POWEROFF)
        return TRUE;
    else
        return FALSE;
}


/*
*
* Fuction Name: card_read_csd
*
* Abstract:
*
*		 1.  De-select the card and send CMD9, and then select the card.
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*
* Output:
*
*		None
*
* Return value:
*
*		Return TRUE if card init successfully, else return FALSE.
*
*/

bool card_read_csd(sd_card_t * card, byte * data)
{
	
    sd_command_t sd_cmd;

    os_memset(&sd_cmd, 0, sizeof(sd_command_t));

    return sd_read_csd(card, &sd_cmd, data);
}

/*
*
* Fuction Name: card_program_csd
*
* Abstract:
*
*		 1.  Program CSD by CMD27.
*
* Input:
*
*		sd_card_t * card [in] [out]: Pointer to the virtual card structure
*			sd_command_t * sd_cmd: Pointer to sd command structure
*
* Output:
*
*		None
*
* Return value:
*
*		Return TRUE if card init successfully, else return FALSE.
*
*/

bool card_program_csd(sd_card_t * card, byte * data)
{

    sd_command_t sd_cmd;

    os_memset(&sd_cmd, 0, sizeof(sd_command_t));
    return sd_program_csd(card, &sd_cmd, data);
}



