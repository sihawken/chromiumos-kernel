/*
 * ILITEK Touch IC driver
 *
 * Copyright (C) 2022 ILI Technology Corporation.
 *
 * Author: Dicky Chiang <dicky_chiang@ilitek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 */

#include "ilitek_v3.h"

void ili_hid_dump_data(void *data, int type, int len, int row_len, const char *name)
{
	int i, row = 31;
	u8 *p8 = NULL;
	s32 *p32 = NULL;
	s16 *p16 = NULL;

	if (!debug_en)
		return;

	if (row_len > 0)
		row = row_len;

	if (data == NULL) {
		ILI_ERR("The data going to dump is NULL\n");
		return;
	}

	pr_cont("\n\n");
	pr_cont("ILITEK: Dump %s data\n", name);
	pr_cont("ILITEK: ");

	if (type == 8)
		p8 = (u8 *) data;
	if (type == 32 || type == 10)
		p32 = (s32 *) data;
	if (type == 16)
		p16 = (s16 *) data;

	for (i = 0; i < len; i++) {
		if (type == 8)
			pr_cont(" %4x ", p8[i]);
		else if (type == 32)
			pr_cont(" %4x ", p32[i]);
		else if (type == 10)
			pr_cont(" %4d ", p32[i]);
		else if (type == 16)
			pr_cont(" %4d ", p16[i]);

		if ((i % row) == row - 1) {
			pr_cont("\n");
			pr_cont("ILITEK: ");
		}
	}
	pr_cont("\n\n");
}

static void dma_clear_reg_setting(void)
{
	/* 1. interrupt t0/t1 enable flag */
	if (ili_hid_ice_mode_bit_mask_write(INTR32_ADDR, INTR32_reg_t0_int_en | INTR32_reg_t1_int_en, (0 << 24)) < 0)
		ILI_ERR("Write %lu at %x failed\n", INTR32_reg_t0_int_en | INTR32_reg_t1_int_en, INTR32_ADDR);

	/* 2. clear tdi_err_int_flag */
	if (ili_hid_ice_mode_bit_mask_write(INTR2_ADDR, INTR2_tdi_err_int_flag_clear, (1 << 18)) < 0)
		ILI_ERR("Write %lu at %x failed\n", INTR2_tdi_err_int_flag_clear, INTR2_ADDR);

	/* 3. clear dma channel 0 src1 info */
	if (ili_hid_ice_mode_write(DMA49_reg_dma_ch0_src1_addr, 0x00000000, 4) < 0)
		ILI_ERR("Write 0x00000000 at %x failed\n", DMA49_reg_dma_ch0_src1_addr);
	if (ili_hid_ice_mode_write(DMA50_reg_dma_ch0_src1_step_inc, 0x00, 1) < 0)
		ILI_ERR("Write 0x0 at %x failed\n", DMA50_reg_dma_ch0_src1_step_inc);
	if (ili_hid_ice_mode_bit_mask_write(DMA50_ADDR, DMA50_reg_dma_ch0_src1_format | DMA50_reg_dma_ch0_src1_en, BIT(31)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA50_reg_dma_ch0_src1_format | DMA50_reg_dma_ch0_src1_en, DMA50_ADDR);

	/* 4. clear dma channel 0 trigger select */
	if (ili_hid_ice_mode_bit_mask_write(DMA48_ADDR, DMA48_reg_dma_ch0_trigger_sel, (0 << 16)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA48_reg_dma_ch0_trigger_sel, DMA48_ADDR);
	if (ili_hid_ice_mode_bit_mask_write(INTR1_ADDR, INTR1_reg_flash_int_flag, (1 << 25)) < 0)
		ILI_ERR("Write %lu at %x failed\n", INTR1_reg_flash_int_flag, INTR1_ADDR);

	/* 5. clear dma flash setting */
	ili_hid_flash_clear_dma();
}

static void dma_trigger_reg_setting(u32 reg_dest_addr, u32 flash_start_addr, u32 copy_size)
{
	int retry = 30;
	u32 stat = 0;

	/* 1. set dma channel 0 clear */
	if (ili_hid_ice_mode_bit_mask_write(DMA48_ADDR, DMA48_reg_dma_ch0_start_clear, (1 << 25)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA48_reg_dma_ch0_start_clear, DMA48_ADDR);

	/* 2. set dma channel 0 src1 info */
	if (ili_hid_ice_mode_write(DMA49_reg_dma_ch0_src1_addr, 0x00041010, 4) < 0)
		ILI_ERR("Write 0x00041010 at %x failed\n", DMA49_reg_dma_ch0_src1_addr);
	if (ili_hid_ice_mode_write(DMA50_reg_dma_ch0_src1_step_inc, 0x00, 1) < 0)
		ILI_ERR("Write 0x00 at %x failed\n", DMA50_reg_dma_ch0_src1_step_inc);
	if (ili_hid_ice_mode_bit_mask_write(DMA50_ADDR, DMA50_reg_dma_ch0_src1_format | DMA50_reg_dma_ch0_src1_en, BIT(31)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA50_reg_dma_ch0_src1_format | DMA50_reg_dma_ch0_src1_en, DMA50_ADDR);

	/* 3. set dma channel 0 src2 info */
	if (ili_hid_ice_mode_bit_mask_write(DMA52_ADDR, DMA52_reg_dma_ch0_src2_en, (0 << 31)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA52_reg_dma_ch0_src2_en, DMA52_ADDR);

	/* 4. set dma channel 0 dest info */
	if (ili_hid_ice_mode_write(DMA53_reg_dma_ch0_dest_addr, reg_dest_addr, 3) < 0)
		ILI_ERR("Write %x at %x failed\n", reg_dest_addr, DMA53_reg_dma_ch0_dest_addr);
	if (ili_hid_ice_mode_write(DMA54_reg_dma_ch0_dest_step_inc, 0x01, 1) < 0)
		ILI_ERR("Write 0x01 at %x failed\n", DMA54_reg_dma_ch0_dest_step_inc);

	if (ili_hid_ice_mode_write(DMA54_ADDR, DMA54_reg_dma_ch0_dest_format | DMA54_reg_dma_ch0_dest_en, BIT(31)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA54_reg_dma_ch0_dest_format | DMA54_reg_dma_ch0_dest_en, DMA54_ADDR);

	/* 5. set dma channel 0 trafer info */
	if (ili_hid_ice_mode_write(DMA55_reg_dma_ch0_trafer_counts, copy_size, 4) < 0)
		ILI_ERR("Write %x at %x failed\n", copy_size, DMA55_reg_dma_ch0_trafer_counts);
	if (ili_hid_ice_mode_bit_mask_write(DMA55_ADDR, DMA55_reg_dma_ch0_trafer_mode, (0 << 24)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA55_reg_dma_ch0_trafer_mode, DMA55_ADDR);

	/* 6. set dma channel 0 int info */
	if (ili_hid_ice_mode_bit_mask_write(INTR33_ADDR, INTR33_reg_dma_ch0_int_en, (1 << 17)) < 0)
		ILI_ERR("Write %lu at %x failed\n", INTR33_reg_dma_ch0_int_en, INTR33_ADDR);

	/* 7. set dma channel 0 trigger select */
	if (ili_hid_ice_mode_bit_mask_write(DMA48_ADDR, DMA48_reg_dma_ch0_trigger_sel, (1 << 16)) < 0)
		ILI_ERR("Write %lu at %x failed\n", DMA48_reg_dma_ch0_trigger_sel, DMA48_ADDR);

	/* 8. set dma flash setting */
	ili_hid_flash_dma_write(flash_start_addr, (flash_start_addr+copy_size), copy_size);

	/* 9. clear flash and dma ch0 int flag */
	if (ili_hid_ice_mode_bit_mask_write(INTR1_ADDR, INTR1_reg_dma_ch1_int_flag | INTR1_reg_flash_int_flag, BIT(16) | BIT(25)) < 0)
		ILI_ERR("Write %lu at %x failed\n", INTR1_reg_dma_ch1_int_flag | INTR1_reg_flash_int_flag, INTR1_ADDR);
	if (ili_hid_ice_mode_bit_mask_write(0x041013, BIT(0), 1) < 0) /* patch */
		ILI_ERR("Write %lu at %x failed\n", BIT(0), 0x041013);

	/* DMA Trigger */
	if (ili_hid_ice_mode_write(FLASH4_reg_rcv_data, 0xFF, 1) < 0)
		ILI_ERR("Trigger DMA failed\n");

	/* waiting for fw reload code completed. */
	while (retry > 0) {
		if (ili_hid_ice_mode_read(INTR1_ADDR, &stat, sizeof(u32)) < 0) {
			ILI_ERR("Read 0x%x error\n", INTR1_ADDR);
			retry--;
			continue;
		}

		ILI_DBG("fw dma stat = %x\n", stat);

		if ((stat & BIT(16)) == BIT(16))
			break;

		retry--;
		usleep_range(1000, 1000);
	}

	if (retry <= 0)
		ILI_ERR("DMA fail: Regsiter = 0x%x Flash = 0x%x, Size = %d\n",
			reg_dest_addr, flash_start_addr, copy_size);

	/* CS High */
	if (ili_hid_ice_mode_write(FLASH0_reg_flash_csb, 0x1, 1) < 0)
		ILI_ERR("Pull CS High failed\n");
	/* waiting for CS status done */
	mdelay(10);
}

int ili_hid_move_mp_code_flash(void)
{
	int ret = 0, retry = 10;
	u32 mp_text_size = 0, mp_andes_init_size = 0, stat = 0;
	u32 mp_flash_addr, mp_size, overlay_start_addr, overlay_end_addr;
	bool dma_trigger_enable = 0;
	u8 cmd[2] = {0};
	u8 data[16] = {0};

	cmd[0] = P5_X_MP_TEST_MODE_INFO;
	ret = ilits->wrapper(cmd, sizeof(u8), data, ilits->protocol->mp_info_len, ON, OFF);
	ili_hid_dump_data(data, 8, ilits->protocol->mp_info_len, 0, "MP overlay info");
	if (ret < 0) {
		ILI_ERR("Failed to write info cmd\n");
		goto out;
	}

	dma_trigger_enable = 0;

	mp_flash_addr = data[3] + (data[2] << 8) + (data[1] << 16);
	mp_size = data[6] + (data[5] << 8) + (data[4] << 16);
	overlay_start_addr = data[9] + (data[8] << 8) + (data[7] << 16);
	overlay_end_addr = data[12] + (data[11] << 8) + (data[10] << 16);

	if (overlay_start_addr != 0x0 && overlay_end_addr != 0x0
		&& data[0] == P5_X_MP_TEST_MODE_INFO)
		dma_trigger_enable = 1;

	ILI_INFO("MP info Overlay: Enable = %d, addr = 0x%x ~ 0x%x, flash addr = 0x%x, mp size = 0x%x\n",
		dma_trigger_enable, overlay_start_addr,
		overlay_end_addr, mp_flash_addr, mp_size);

	if (ilits->chip->core_ver >= CORE_VER_1700) {
		cmd[0] = P5_X_NEW_CONTROL_FORMAT;
	} else {
		cmd[0] = P5_X_MODE_CONTROL;
	}
	cmd[1] = P5_X_FW_TEST_MODE;
	ret = ilits->wrapper(cmd, 2, NULL, 0, ON, OFF);
	if (ret < 0)
		goto out;

	/* Check if ic is ready switching test mode from demo mode */
	ilits->actual_tp_mode = P5_X_FW_AP_MODE;
	ret = ili_hid_ic_check_busy(20, 50, ON); /* Set busy as 0x41 */
	if (ret < 0)
		goto out;

	ilits->ice_flash_cs_ctrl = DISABLE;
	if (ilits->cascade_info_block.nNum != 0) {
		ret = ili_hid_ice_mode_ctrl_by_mode(ENABLE, OFF, BOTH);
	} else {
		ret = ili_hid_ice_mode_ctrl(ENABLE, OFF);
	}
	ilits->ice_flash_cs_ctrl = ENABLE;

	if (ret < 0)
		goto out;

	if (dma_trigger_enable) {
		mp_andes_init_size = overlay_start_addr;
		mp_text_size = (mp_size - overlay_end_addr) + 1;
		ILI_INFO("MP andes init size = %d , MP text size = %d\n", mp_andes_init_size, mp_text_size);

		dma_clear_reg_setting();

		ILI_INFO("[Move ANDES.INIT to DRAM]\n");
		dma_trigger_reg_setting(0, mp_flash_addr, mp_andes_init_size);	 /* DMA ANDES.INIT */

		dma_clear_reg_setting();

		ILI_INFO("[Move MP.TEXT to DRAM]\n");
		dma_trigger_reg_setting(overlay_end_addr, (mp_flash_addr + overlay_start_addr), mp_text_size);

		dma_clear_reg_setting();
	} else {
		if (ilits->cascade_info_block.nNum != 0) {
			/* DMA Trigger */
			if (ili_hid_ice_mode_write_by_mode(FLASH4_reg_rcv_data, 0xFF, 1, BOTH) < 0)
				ILI_ERR("Trigger DMA failed\n");

			/* waiting for fw reload code completed. */
			while (retry > 0) {
				if (ili_hid_ice_mode_read_by_mode(INTR1_FLASH_INT_FLAG, &stat, sizeof(u32), MASTER) < 0) {
					ILI_ERR("Read 0x%x error\n", INTR1_FLASH_INT_FLAG);
					retry--;
					continue;
				}

				ILI_DBG("fw dma stat = 0x%x\n", stat);

				if ((stat & BIT(1)) == BIT(1))
					break;

				retry--;
				usleep_range(10000, 10000);
			}

			if (retry <= 0)
				ILI_ERR("Polling DMA fail: Regsiter = 0x%X state = 0x%X\n", INTR1_FLASH_INT_FLAG, stat);

			/* CS High */
			if (ili_hid_ice_mode_write_by_mode(FLASH0_reg_flash_csb, 0x1, 1, BOTH) < 0)
				ILI_ERR("Pull CS High failed\n");

			/* waiting for CS status done */
			mdelay(10);
		} else {
			if (ili_hid_ice_mode_write(FLASH4_reg_rcv_data, 0xFF, 1) < 0)
				ILI_ERR("Trigger DMA failed\n");

			/* waiting for fw reload code completed. */
			while (retry > 0) {
				if (ili_hid_ice_mode_read(INTR1_FLASH_INT_FLAG, &stat, sizeof(u32)) < 0) {
					ILI_ERR("Read 0x%x error\n", INTR1_FLASH_INT_FLAG);
					retry--;
					continue;
				}

				ILI_DBG("fw dma stat = 0x%x\n", stat);

				if ((stat & BIT(1)) == BIT(1))
					break;

				retry--;
				usleep_range(10000, 10000);
			}

			if (retry <= 0)
				ILI_ERR("Polling DMA fail: Regsiter = 0x%X state = 0x%X\n", INTR1_FLASH_INT_FLAG, stat);

			/* CS High */
			if (ili_hid_ice_mode_write(FLASH0_reg_flash_csb, 0x1, 1) < 0)
				ILI_ERR("Pull CS High failed\n");

			/* waiting for CS status done */
			mdelay(10);
		}
	}

	if (ilits->cascade_info_block.nNum != 0) {
		if (ili_hid_cascade_reset_ctrl(TP_IC_WHOLE_RST_WITHOUT_FLASH, false) < 0)
			ILI_ERR("IC whole reset without flash failed during moving mp code\n");
	} else {
		if (ili_hid_reset_ctrl(TP_IC_WHOLE_RST_WITHOUT_FLASH) < 0)
			ILI_ERR("IC whole reset without flash failed during moving mp code\n");
	}

	ret = ili_hid_ice_mode_ctrl(DISABLE, OFF);
	if (ret < 0)
		goto out;

	/* Check if ic is already in test mode */
	ilits->actual_tp_mode = P5_X_FW_TEST_MODE; /* set busy as 0x51 */
	ret = ili_hid_ic_check_busy(20, 50, ON);
	if (ret < 0)
		ILI_ERR("Check cdc timeout failed after moved mp code\n");

	mdelay(1);
	cmd[0] = 0xF2;
	cmd[1] = 0x03;
	ret = ilits->wrapper(cmd, 2, NULL, 0, OFF, OFF);
	if (ret < 0)
		ILI_ERR("set mp report mode to HID\n");
out:
	return ret;
}

int ili_hid_move_gesture_code_flash(int mode)
{
	int ret = 0;
	u8 data_type = P5_X_FW_SIGNAL_DATA_MODE;

	/*
	 * NOTE: If functions need to be added during suspend,
	 * they must be called before gesture cmd reaches to FW.
	 */

	ILI_INFO("Gesture mode = %d\n",  mode);
	ret = ili_hid_set_tp_data_len(mode, true, &data_type);

	return ret;
}

void ili_hid_set_gesture_symbol(void)
{
	u8 cmd[7] = {0};
	struct gesture_symbol *ptr_sym = &ilits->ges_sym;
	u8 *ptr;

	ptr = (u8 *) ptr_sym;
	cmd[0] = P5_X_READ_DATA_CTRL;
	cmd[1] = 0x01;
	cmd[2] = 0x0A;
	cmd[3] = 0x08;
	cmd[4] = ptr[0];
	cmd[5] = ptr[1];
	cmd[6] = ptr[2];

	ili_hid_dump_data(cmd, 8, sizeof(cmd), 0, "Gesture symbol");

	if (ilits->wrapper(cmd, 2, NULL, 0, ON, OFF) < 0) {
		ILI_ERR("Write pre cmd failed\n");
		return;
	}

	if (ilits->wrapper(&cmd[1], (sizeof(cmd) - 1), NULL, 0, ON, OFF)) {
		ILI_ERR("Write gesture symbol fail\n");
		return;
	}

	ILI_DBG(" double_tap = %d\n", ilits->ges_sym.double_tap);
	ILI_DBG(" alphabet_line_2_top = %d\n", ilits->ges_sym.alphabet_line_2_top);
	ILI_DBG(" alphabet_line_2_bottom = %d\n", ilits->ges_sym.alphabet_line_2_bottom);
	ILI_DBG(" alphabet_line_2_left = %d\n", ilits->ges_sym.alphabet_line_2_left);
	ILI_DBG(" alphabet_line_2_right = %d\n", ilits->ges_sym.alphabet_line_2_right);
	ILI_DBG(" alphabet_w = %d\n", ilits->ges_sym.alphabet_w);
	ILI_DBG(" alphabet_c = %d\n", ilits->ges_sym.alphabet_c);
	ILI_DBG(" alphabet_E = %d\n", ilits->ges_sym.alphabet_E);
	ILI_DBG(" alphabet_V = %d\n", ilits->ges_sym.alphabet_V);
	ILI_DBG(" alphabet_O = %d\n", ilits->ges_sym.alphabet_O);
	ILI_DBG(" alphabet_S = %d\n", ilits->ges_sym.alphabet_S);
	ILI_DBG(" alphabet_Z = %d\n", ilits->ges_sym.alphabet_Z);
	ILI_DBG(" alphabet_V_down = %d\n", ilits->ges_sym.alphabet_V_down);
	ILI_DBG(" alphabet_V_left = %d\n", ilits->ges_sym.alphabet_V_left);
	ILI_DBG(" alphabet_V_right = %d\n", ilits->ges_sym.alphabet_V_right);
	ILI_DBG(" alphabet_two_line_2_bottom= %d\n", ilits->ges_sym.alphabet_two_line_2_bottom);
	ILI_DBG(" alphabet_F= %d\n", ilits->ges_sym.alphabet_F);
	ILI_DBG(" alphabet_AT= %d\n", ilits->ges_sym.alphabet_AT);

}

u8 ili_hid_calc_packet_checksum(u8 *packet, int len)
{
	int i;
	s32 sum = 0;

	for (i = 0; i < len; i++)
		sum += packet[i];

	return (u8) ((-sum) & 0xFF);
}

int ili_hid_touch_esd_gesture_flash(void)
{
	int ret = 0, retry = 100;
	u32 answer = 0, slave_answer = 0;
	int ges_pwd_addr = I2C_ESD_GESTURE_CORE146_PWD_ADDR;
	int ges_pwd = ESD_GESTURE_CORE146_PWD;
	int ges_run = I2C_ESD_GESTURE_CORE146_RUN;
	int pwd_len = 2;
	u8 data_type = P5_X_FW_SIGNAL_DATA_MODE;

	if (ilits->chip->core_ver < CORE_VER_1460) {
		ges_pwd_addr = I2C_ESD_GESTURE_PWD_ADDR;
		ges_pwd = ESD_GESTURE_PWD;
		ges_run = I2C_ESD_GESTURE_RUN;
		pwd_len = 4;
	}

	if (ilits->cascade_info_block.nNum != 0) {
		ret = ili_hid_ice_mode_ctrl_by_mode(ENABLE, OFF, BOTH);
	} else {
		ret = ili_hid_ice_mode_ctrl(ENABLE, OFF);
	}
	
	if (ret < 0) {
		ILI_ERR("Enable ice mode failed during gesture recovery\n");
		return ret;
	}

	ILI_INFO("ESD Gesture PWD Addr = 0x%X, PWD = 0x%X, GES_RUN = 0%X, core_ver = 0x%X\n",
		ges_pwd_addr, ges_pwd, ges_run, ilits->chip->core_ver);

	/* write a special password to inform FW go back into gesture mode */
	if (ilits->cascade_info_block.nNum != 0) {
		ret = ili_hid_ice_mode_write_by_mode(ges_pwd_addr, ges_pwd, pwd_len, BOTH);
	} else {
		ret = ili_hid_ice_mode_write(ges_pwd_addr, ges_pwd, pwd_len);
	}
	
	if (ret < 0) {
		ILI_ERR("write password failed\n");
		goto out;
	}

	/* HW reset gives effect to FW receives password successed */
	ilits->actual_tp_mode = P5_X_FW_AP_MODE;

	if (ilits->cascade_info_block.nNum != 0) {
		ret = ili_hid_cascade_reset_ctrl(ilits->reset, false);
	} else {
		ret = ili_hid_reset_ctrl(ilits->reset);
	}

	if (ret < 0) {
		ILI_ERR("TP Reset failed during gesture recovery\n");
		goto out;
	}

	if (ilits->cascade_info_block.nNum != 0) {
		ili_hid_ice_mode_ctrl_by_mode(ENABLE, ON, BOTH);
	} else {
		ret = ili_hid_ice_mode_ctrl(ENABLE, ON);
	}

	if (ret < 0) {
		ILI_ERR("Enable ice mode failed during gesture recovery\n");
		goto out;
	}

	/* polling Cascade Slave another specific register to see if gesutre is enabled properly */
	if (ilits->cascade_info_block.nNum != 0) {
		do {
			ret = ili_hid_ice_mode_read_by_mode(ges_pwd_addr, &slave_answer, pwd_len, SLAVE);
			
			if (ret < 0) {
				ILI_ERR("Read Slave gesture answer error\n");
				goto out;
			}

			if (slave_answer != ges_run)
				ILI_INFO("ret = 0x%X, slave_answer = 0x%X\n", slave_answer, ges_run);

			mdelay(2);
		} while (slave_answer != ges_run && --retry > 0);
	}

	/* polling another specific register to see if gesutre is enabled properly */
	do {
		ret = ili_hid_ice_mode_read_by_mode(ges_pwd_addr, &answer, pwd_len, MASTER);
		
		if (ret < 0) {
			ILI_ERR("Read Master gesture answer error\n");
			goto out;
		}

		if (answer != ges_run)
			ILI_INFO("ret = 0x%X, slave_answer = 0x%X\n", answer, ges_run);

		mdelay(2);
	} while (answer != ges_run && --retry > 0);

	if (retry <= 0) {
		ILI_ERR("Enter gesture failed\n");
		ret = -1;
		goto out;
	}

	ILI_INFO("0x%X Enter gesture successfully\n", answer);

out:
	if (ilits->cascade_info_block.nNum != 0) {
		ili_hid_ice_mode_ctrl_by_mode(DISABLE, ON, BOTH);
	} else {
		if (ili_hid_ice_mode_ctrl(DISABLE, ON) < 0) {
			ILI_ERR("Disable ice mode failed during gesture recovery\n");
		}
	}

	if (ret >= 0) {
		ilits->actual_tp_mode = P5_X_FW_GESTURE_MODE;
		ili_hid_set_tp_data_len(ilits->gesture_mode, false, &data_type);
	}

	return ret;
}