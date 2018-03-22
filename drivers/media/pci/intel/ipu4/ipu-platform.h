/* SPDX-License_Identifier: GPL-2.0 */
/* Copyright (C) 2013 - 2018 Intel Corporation */

#ifndef IPU_PLATFORM_H
#define IPU_PLATFORM_H

#define IPU_NAME			"intel-ipu4"

#define IPU_CPD_FIRMWARE_NAME	"ipu4p_cpd.bin"

/*
 * The following definitions are encoded to the media_device's model field so
 * that the software components which uses IPU driver can get the hw stepping
 * information.
 */
#define IPU_MEDIA_DEV_MODEL_NAME	"ipu4p"

/* declearations, definitions in ipu4-devel.c */
extern const struct ipu_isys_internal_pdata isys_ipdata;
extern const struct ipu_psys_internal_pdata psys_ipdata;
extern const struct ipu_buttress_ctrl isys_buttress_ctrl;
extern const struct ipu_buttress_ctrl psys_buttress_ctrl;

/* definitions in ipu4-isys.c */
extern struct ipu_trace_block isys_trace_blocks[];
/* definitions in ipu4-psys.c */
extern struct ipu_trace_block psys_trace_blocks[];

#endif
