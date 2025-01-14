/* SPDX-License-Identifier: MIT */
/*
 * Copyright © 2019 Intel Corporation
 */

#ifndef __INTEL_QUIRKS_H__
#define __INTEL_QUIRKS_H__

#include <linux/types.h>

struct intel_display;
struct intel_dp;
struct drm_dp_dpcd_ident;

enum intel_quirk_id {
	QUIRK_BACKLIGHT_PRESENT,
	QUIRK_INCREASE_DDI_DISABLED_TIME,
	QUIRK_INCREASE_T12_DELAY,
	QUIRK_INVERT_BRIGHTNESS,
	QUIRK_LVDS_SSC_DISABLE,
	QUIRK_NO_PPS_BACKLIGHT_POWER_HOOK,
<<<<<<< HEAD   (5086fc23a5a4236fc7cc06aa92329d729761465d UPSTREAM: arm64: dts: mediatek: Add MT8186 Ponyta Chromebook)
	QUIRK_FW_SYNC_LEN,
||||||| BASE   (6f38969928fbddeb3efd394fc759c19cf4bc7605 CHROMIUM: sound: soc/mediatek: Adjust the dai-link position)
=======
	QUIRK_SKIP_LINK_CHECK,
>>>>>>> CHANGE (93b41cad381ad306bf523ee7dbdc82329ae221db FROMLIST: BACKPORT: drm/i915/display: Add skip link check qu)
};

void intel_init_quirks(struct intel_display *display);
void intel_init_dpcd_quirks(struct intel_dp *intel_dp,
			    const struct drm_dp_dpcd_ident *ident);
bool intel_has_quirk(struct intel_display *display, enum intel_quirk_id quirk);
bool intel_has_dpcd_quirk(struct intel_dp *intel_dp, enum intel_quirk_id quirk);

#endif /* __INTEL_QUIRKS_H__ */
