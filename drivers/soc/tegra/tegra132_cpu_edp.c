/*
 * Copyright (c) 2014, NVIDIA CORPORATION. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/cpufreq.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <soc/tegra/tegra-edp.h>

#include "tegra_edp_private.h"

static const int tegra132_leakage_ijk_common[4][4][4] = {
	/* i = 0 */
	{ {     37941815,   -34693402,    7820012,   -441775, },
	  {   -120688312,   110469778,  -24921798,   1406135, },
	  {    125400868,  -114967356,   25961411,  -1462457, },
	  {    -42517654,    39125172,   -8844968,    497219, },
	},
	/* i = 1 */
	{ {    -50381367,    44032432,   -9833725,    555725, },
	  {    160275950,  -139793882,   31257629,  -1764975, },
	  {   -166543984,   144936902,  -32453803,   1830681, },
	  {     56516540,   -49076991,   11008971,   -619802, },
	},
	/* i = 2 */
	{ {     17384788,   -15152169,    3354364,   -189265, },
	  {    -55185216,    48061420,  -10652770,    601257, },
	  {     57179883,   -49766548,   11046206,   -623597, },
	  {    -19334275,    16829382,   -3741212,    211201, },
	},
	/* i = 3 */
	{ {     -1678751,     1460723,    -322310,     18193, },
	  {      5323806,    -4629524,    1022876,    -57779, },
	  {     -5509910,     4788629,   -1059681,     59896, },
	  {      1861103,    -1617204,     358518,    -20274, },
	},

};

#define TEGRA132_EDP_PARAMS_COMMON_PART					\
	.temp_scaled      = 10,						\
	.dyn_scaled       = 1000,					\
	.dyn_consts_n     = { 3900, 5900 }, /* { save: 2700, 5900 } */	\
	.consts_scaled    = 100,					\
	.leakage_consts_n = { 100, 100 }, /* { save: 60, 100 } */	\
	.ijk_scaled       = 1000,					\
	.leakage_min      = 30,						\
	.leakage_consts_ijk = tegra132_leakage_ijk_common

static const struct tegra_edp_cpu_leakage_params tegra132_leakage_params[] = {
	{
		.cpu_speedo_id      = 1, /* array-index[0] is DSC */
		TEGRA132_EDP_PARAMS_COMMON_PART,
		.safety_cap = { 2500000, 2300000, },
	},
};

static unsigned int tegra132_edp_get_max_cpu_freq(void)
{
	struct cpufreq_frequency_table *table = cpufreq_frequency_get_table(0);
	unsigned int freq = 0;
	int i;

	for (i = 0; table[i].frequency != CPUFREQ_TABLE_END; i++) {
		if (table[i].frequency == CPUFREQ_ENTRY_INVALID)
			continue;

		if (table[i].frequency > freq)
			freq = table[i].frequency;
	}

	return freq;
}

int tegra132_cpu_edp_init(struct device_node *cpu_edp_dn)
{
	struct platform_device *pdev;
	struct tegra_edp *edp;

	pdev = of_find_device_by_node(cpu_edp_dn);
	if (!pdev) {
		dev_err(&pdev->dev, "Failed to get cpu edp device\n");
		return -EINVAL;
	}

	edp = dev_get_drvdata(&pdev->dev);

	edp->params = tegra132_leakage_params;
	edp->params_size = ARRAY_SIZE(tegra132_leakage_params);

	edp->max_cpu_freq = tegra132_edp_get_max_cpu_freq();

	return 0;
}
