/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#ifndef __RK3288_DRM_DMC_H_
#define __RK3288_DRM_DMC_H_

/**rk fb events**/
#define RK_LF_STATUS_FC	0xef
#define RK_LF_STATUS_FR	0xee
#define RK_LF_STATUS_NC	0xfe
#define RK_LF_MAX_TIMEOUT	(1600000UL << 6)  /*>0.64s*/

struct vop_frame_dmc_t {
	unsigned long long last_framedone_t;
	unsigned long long framedone_t;
};

unsigned long rockchip_get_prmry_screen_ft(void);
unsigned long rockchip_get_prmry_screen_vbt(void);
unsigned long long rockchip_get_prmry_screen_framedone_t(void);
bool rockchip_poll_wait_frame_complete(void);

#endif  /*__RK3288_DRM_DMC_H_*/
