/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __APUSYS_PM_DOMAINS_H
#define __APUSYS_PM_DOMAINS_H

#define APUSYS_PD_IPUIF_HW_CG		BIT(0)
#define APUSYS_PD_CAPS(_pd, _x)	((_pd)->data->caps & (_x))

struct apusys_domain_data {
	int domain_idx;
	u8 caps;
};

struct apusys_subdomain {
	int origin;
	int subdomain;
};

struct apusys_data {
	const struct apusys_domain_data *domains_data;
	int num_domains;
	const struct apusys_subdomain *subdomains;
	int num_subdomains;
};

#endif /* __APUSYS_PM_DOMAINS_H */
