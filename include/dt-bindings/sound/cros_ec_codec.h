/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright 2019 Google, Inc.
 */
#ifndef __DT_CROS_EC_CODEC_H
#define __DT_CROS_EC_CODEC_H

#define EC_CODEC_FEATURE_DMIC		(1L << 0)
#define EC_CODEC_FEATURE_I2S_RX		((1L << 1) | EC_CODEC_FEATURE_DMIC)
#define EC_CODEC_FEATURE_WOV		((1L << 2) | EC_CODEC_FEATURE_DMIC)

#endif /* __DT_CROS_EC_CODEC_H */
