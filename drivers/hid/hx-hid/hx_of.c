// SPDX-License-Identifier: GPL-2.0
/*  Himax Driver Code for Common IC to simulate HID
 *
 *  Copyright (C) 2023 Himax Corporation.
 *
 *  This software is licensed under the terms of the GNU General Public
 *  License version 2,  as published by the Free Software Foundation,  and
 *  may be copied,  distributed,  and modified under those terms.
 *
 *  This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#include "hx_core.h"

#define UNUSED(x) ((void)(x))
static const char default_fw_name[] = BOOT_UPGRADE_FWNAME;

int himax_parse_dt(struct device_node *dt, struct himax_platform_data *pdata)
{
	static char pid_fw_name[ARRAY_SIZE(default_fw_name) + 5 + 4 + 1] = {0};
	const int pid_prop_args = 2;
	uint32_t data = 0;
	int id_gpios[8] = {0};
	int counter = 0;
	int i = 0;
	int tmp = 0;
	s16 id_value = -1;

	UNUSED(default_fw_name);
	if (!dt || !pdata) {
		E("DT: dev or pdata is NULL");
		return -EINVAL;
	}
	pdata->gpio_irq = of_get_named_gpio(dt, "himax,irq-gpio", 0);
	if (!gpio_is_valid(pdata->gpio_irq))
		I(" DT:gpio_irq value is not valid");

	pdata->gpio_reset = of_get_named_gpio(dt, "himax,rst-gpio", 0);
	if (!gpio_is_valid(pdata->gpio_reset))
		I(" DT:gpio_rst value is not valid");

	pdata->gpio_3v3_en = of_get_named_gpio(dt, "himax,3v3-gpio", 0);
	if (!gpio_is_valid(pdata->gpio_3v3_en))
		I(" DT:gpio_3v3_en value is not valid");

	I(" DT:gpio_irq=%d, gpio_rst=%d, gpio_3v3_en=%d",
			pdata->gpio_irq,
			pdata->gpio_reset,
			pdata->gpio_3v3_en);

	counter = of_gpio_named_count(dt, "himax,id-gpios");
	if (counter > 0) {
		for (i = 0 ; i < counter ; i++) {
			id_gpios[i] = of_get_named_gpio(dt, "himax,id-gpios", i);
			if (!gpio_is_valid(id_gpios[i])) {
				I(" DT:gpio-id value is not valid");
				return -EIO;
			}
			I(" DT:gpio-id[%d]=%d", i, id_gpios[i]);
		}
		id_value = 0;
		for (i = 0 ; i < counter ; i++) {
			gpio_direction_input(id_gpios[i]);
			id_value |= gpio_get_value(id_gpios[i]) << i;
		}
		I(" DT:gpio-id value=%04X", id_value);
		pdata->panel_id = id_value;
	} else {
		pdata->panel_id = -1;
		D(" DT:gpio-id not found");
	}

	if (of_get_property(dt, "himax,pid", &data)) {
		counter = data / (sizeof(u32) * pid_prop_args);
		
		if (!counter) {
			// default case, no id->pid mappings
			if (of_property_read_u32(dt, "himax,pid", &data)) {
				pdata->pid = 0;
				D(" DT:himax,pid not found");
				goto GET_PID_END;
			} else {
				goto GET_PID_VALUE;
			}
		
			if (id_value < 0) {
				E(" DT:himax,pid has no matched for id_value=%04X", id_value);
				pdata->pid = 0;
				goto GET_PID_END;
			}

			for (i = 0; i < counter; i++) {
				if (of_property_read_u32_index(dt, "himax,pid",
								i * pid_prop_args, &tmp)) {
					D(" DT:himax,pid parsing error!");
					pdata->pid = 0;
					goto GET_PID_END;
				}

				if (of_property_read_u32_index(dt, "himax,pid",
								i * pid_prop_args + 1, &data)) {
					D(" DT:himax,pid parsing error!");
					pdata->pid = 0;
					goto GET_PID_END;
				}

				if (tmp == id_value) {
					I(" DT:himax,pid mapping: id=%04X => pid=%04X, matched!",
					tmp, data);
					i = counter;
				} else {
					I(" DT:himax,pid mapping: id=%04X => pid=%04X", tmp, data);
				}
			}

			if (counter == i) {
				E(" DT:himax,pid has no matched for id_value=%04X", id_value);
				pdata->pid = 0;
				goto GET_PID_END;
			}

GET_PID_VALUE:
			g_fw_boot_upgrade_name = pid_fw_name;
			pdata->pid = data;
			snprintf(pid_fw_name, sizeof(pid_fw_name), "%s_%04X%s",
				BOOT_UPGRADE_FWNAME, pdata->pid, ".bin");
			I(" DT:himax,pid=%04X, fw_name=%s",
				pdata->pid, pid_fw_name);
		} else {
			pdata->pid = 0;
			D(" DT:himax,pid not found");
		}
	}

	if (of_property_read_u32(dt, "himax,fw_size", &data)) {
		pdata->dt_fw_size = 0;
		D(" DT:himax,fw_size not found");
	} else {
		pdata->dt_fw_size = data;
		I(" DT:himax,fw_size=%d", pdata->dt_fw_size);
	}

	// himax,ic_det_delay unit is millisecond
	if (of_property_read_u32(dt, "himax,ic_det_delay", &data)) {
		pdata->ic_det_delay = 0;
		D(" DT:himax,ic_det_delay not found");
	} else {
		pdata->ic_det_delay = data;
		I(" DT:himax,ic_det_delay=%d", pdata->ic_det_delay);
	}
GET_PID_END:

	//himax,ic_resume_delay unit is millisecond
	if (of_property_read_u32(dt, "himax,ic_resume_delay", &data)) {
		pdata->ic_resume_delay = 0;
		D(" DT:himax,ic_resume_delay not found");
	} else {
		pdata->ic_resume_delay = data;
		I(" DT:himax,ic_resume_delay=%d", pdata->ic_resume_delay);
	}

#if defined(HX_TP_TRIGGER_LCM_RST)
	pdata->lcm_rst = of_get_named_gpio(dt, "himax,lcm-rst", 0);

	if (!gpio_is_valid(pdata->lcm_rst))
		I(" DT:tp-rst value is not valid");

	I(" DT:pdata->lcm_rst=%d",
		pdata->lcm_rst);
#endif

#if defined(HX_FIRMWARE_HEADER)
	mapping_panel_id_from_dt(dt);
#endif

	return 0;
}
