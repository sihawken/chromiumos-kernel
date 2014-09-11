/*
 * Rockchip SoC Mali-T764 platform-dependent codes
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */

#ifndef _KBASE_PLATFORM_H_
#define _KBASE_PLATFORM_H_

#define MALI_T7XX_DEFAULT_CLOCK 100000
#define MALI_KHZ				1000

/* Versatile Express (VE) configuration defaults shared between
 * config_attributes[]
 * and config_attributes_hw_issue_8408[]. Settings are not shared for
 * JS_HARD_STOP_TICKS_SS and JS_RESET_TICKS_SS.
 */
#define KBASE_VE_MEMORY_PER_PROCESS_LIMIT       (512 * 1024 * 1024UL)
#define KBASE_VE_MEMORY_OS_SHARED_MAX           (2048 * 1024 * 1024UL)
#define KBASE_VE_MEMORY_OS_SHARED_PERF_GPU      KBASE_MEM_PERF_FAST
#define KBASE_VE_GPU_FREQ_KHZ_MAX               500000
#define KBASE_VE_GPU_FREQ_KHZ_MIN               100000

#define KBASE_VE_JS_SCHEDULING_TICK_NS_DEBUG    15000000u
/* 15ms, an agressive tick for testing purposes.
 * This will reduce performance significantly
 */
#define KBASE_VE_JS_SOFT_STOP_TICKS_DEBUG       1
/* between 15ms and 30ms before soft-stop a job */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_DEBUG    333
/* 5s before hard-stop */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_8401_DEBUG 2000
/* 30s before hard-stop, for a certain GLES2 test at 128x128
 * (bound by combined vertex+tiler job) - for issue 8401
 */
#define KBASE_VE_JS_HARD_STOP_TICKS_NSS_DEBUG   100000
/* 1500s (25mins) before NSS hard-stop */
#define KBASE_VE_JS_RESET_TICKS_SS_DEBUG        500
/* 45s before resetting GPU, for a certain GLES2 test at
 * 128x128 (bound by combined vertex+tiler job)
 */
#define KBASE_VE_JS_RESET_TICKS_SS_8401_DEBUG   3000
/* 7.5s before resetting GPU - for issue 8401 */
#define KBASE_VE_JS_RESET_TICKS_NSS_DEBUG       100166
/* 1502s before resetting GPU */

#define KBASE_VE_JS_SCHEDULING_TICK_NS          2500000000u	/* 2.5s */
#define KBASE_VE_JS_SOFT_STOP_TICKS             1
/* 2.5s before soft-stop a job */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS          2
/* 5s before hard-stop */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_8401     12
/* 30s before hard-stop, for a certain GLES2 test at
 * 128x128 (bound by combined vertex+tiler job) - for issue 8401
 */
#define KBASE_VE_JS_HARD_STOP_TICKS_NSS         600
/* 1500s before NSS hard-stop */
#define KBASE_VE_JS_RESET_TICKS_SS              3
/* 7.5s before resetting GPU */
#define KBASE_VE_JS_RESET_TICKS_SS_8401         18
/* 45s before resetting GPU, for a certain GLES2 test at
 *128x128 (bound by combined vertex+tiler job) - for issue 8401
 */
#define KBASE_VE_JS_RESET_TICKS_NSS             601
/* 1502s before resetting GPU */

#define KBASE_VE_JS_RESET_TIMEOUT_MS            500
/* 3s before cancelling stuck jobs */
#define KBASE_VE_JS_CTX_TIMESLICE_NS            1000000
/* 1ms - an agressive timeslice for testing purposes
 *(causes lots of scheduling out for >4 ctxs)
 */
#define KBASE_VE_SECURE_BUT_LOSS_OF_PERFORMANCE	((uintptr_t)MALI_FALSE)
/* By default we prefer performance over security on
 * r0p0-15dev0 and KBASE_CONFIG_ATTR_ earlier
 */
#define KBASE_VE_CPU_SPEED_FUNC                 (NULL)

struct rk_mali_context {
	struct clk *aclk;
	struct clk *sclk;
	bool mali_power_status;
};

/* All things that are needed for the Linux port. */
void kbase_platform_clock_off(struct kbase_device *kbdev);
int kbase_platform_clock_on(struct kbase_device *kbdev);

#endif				/* _KBASE_PLATFORM_H_ */
