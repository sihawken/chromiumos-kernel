/*
 * drivers/watchdog/pegmatite_wdt.c
 *
 * Watchdog driver for Pegmatite processors
 *
 * This file is licensed under  the terms of the GNU General Public
 * License version 2. This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/watchdog.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/spinlock.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/of_address.h>

/*
 * Watchdog timer block registers.
 */
#define TWR 0x0
#define TTCR 0x4
#define TCR 0x8
#define TSR 0xc

#define WDT_ENABLE		0x80000000
#define WDT_SERVICE_MASK	0xffff
#define WDT_TIMEBASE_MASK	0x70
#define WDT_TIMEBASE_SHIFT      4
#define WDT_ONE_US		0
#define WDT_TEN_US		1
#define WDT_100_US		2
#define WDT_ONE_MS		3
#define WDT_TEN_MS		4
#define WDT_100_MS		5
#define WDT_BUS_CLK		6
#define WDT_EXTERNAL		7
#define WDT_CONTINUOUS_MODE	0x2
#define WDT_TIMER_ENABLE	0x1
#define WDT_MAX_CYCLE_COUNT	0xffffffff
#define WDT_MAX_DURATION	0xffffffff / 1000

static bool nowayout = WATCHDOG_NOWAYOUT;
static int heartbeat = -1;		/* module parameter (seconds) */

struct pegmatite_wdt_data {
	struct watchdog_device wdt;
	void __iomem *reg;
	spinlock_t lock;
};

static int pegmatite_wdt_ping(struct watchdog_device *wdt_dev)
{
	struct pegmatite_wdt_data *wdt = watchdog_get_drvdata(wdt_dev);
	u32 val;

	spin_lock(&wdt->lock);

	/* Read the service field of TWR */
	val = (readl(wdt->reg + TWR) & WDT_SERVICE_MASK);

	/* xor it with 0xf */
	val ^= 0xf;

	/* Write it back */
	writel(WDT_ENABLE | val, wdt->reg + TWR);

	spin_unlock(&wdt->lock);
	return 0;
}

static int pegmatite_wdt_start(struct watchdog_device *wdt_dev)
{
	struct pegmatite_wdt_data *wdt = watchdog_get_drvdata(wdt_dev);

	spin_lock(&wdt->lock);

	/* Set watchdog duration in milliseconds */
	writel(wdt_dev->timeout * 1000, wdt->reg + TTCR);

	/* Set timer enable, continuous mode, and 1ms timebase */
	writel(WDT_TIMER_ENABLE | WDT_CONTINUOUS_MODE | (WDT_ONE_MS << WDT_TIMEBASE_SHIFT), wdt->reg + TCR);

	writel(WDT_ENABLE, wdt->reg + TWR);

	spin_unlock(&wdt->lock);
	return 0;
}

static int pegmatite_wdt_stop(struct watchdog_device *wdt_dev)
{
	struct pegmatite_wdt_data *wdt = watchdog_get_drvdata(wdt_dev);

	spin_lock(&wdt->lock);

	writel(~WDT_ENABLE, wdt->reg + TWR);

	/* Disable timer */
	writel(~WDT_TIMER_ENABLE, wdt->reg + TCR);

	spin_unlock(&wdt->lock);
	return 0;
}

static unsigned int pegmatite_wdt_get_timeleft(struct watchdog_device *wdt_dev)
{
	struct pegmatite_wdt_data *wdt = watchdog_get_drvdata(wdt_dev);
	unsigned int time_left;

	spin_lock(&wdt->lock);

	/* Read status */
	time_left = readl(wdt->reg + TSR) / 1000;

	spin_unlock(&wdt->lock);

	return time_left;
}

static int pegmatite_wdt_set_timeout(struct watchdog_device *wdt_dev,
				 unsigned int timeout)
{
	wdt_dev->timeout = timeout;
	return 0;
}

static const struct watchdog_info pegmatite_wdt_info = {
	.options = WDIOF_SETTIMEOUT | WDIOF_KEEPALIVEPING | WDIOF_MAGICCLOSE,
	.identity = "Pegmatite Watchdog",
};

static const struct watchdog_ops pegmatite_wdt_ops = {
	.owner = THIS_MODULE,
	.start = pegmatite_wdt_start,
	.stop = pegmatite_wdt_stop,
	.ping = pegmatite_wdt_ping,
	.set_timeout = pegmatite_wdt_set_timeout,
	.get_timeleft = pegmatite_wdt_get_timeleft,
};

static int pegmatite_wdt_probe(struct platform_device *pdev)
{
	int ret;
	struct watchdog_device *wdt_dev;
	struct pegmatite_wdt_data *wdt;

	wdt_dev = devm_kzalloc(&pdev->dev, sizeof(*wdt_dev), GFP_KERNEL);
	if (!wdt_dev) {
		dev_err(&pdev->dev, "Failed to allocate memory for watchdog device");
		return -ENOMEM;
	}
	platform_set_drvdata(pdev, wdt_dev);

	wdt = devm_kzalloc(&pdev->dev, sizeof(*wdt), GFP_KERNEL);
	if (!wdt) {
		dev_err(&pdev->dev, "Failed to allocate memory for watchdog data");
		return -ENOMEM;
	}
	wdt_dev->info = &pegmatite_wdt_info;
	wdt_dev->ops = &pegmatite_wdt_ops;
	wdt_dev->min_timeout = 1;
	wdt_dev->max_timeout = WDT_MAX_DURATION;
	wdt_dev->timeout = WDT_MAX_DURATION;
	watchdog_set_drvdata(wdt_dev, wdt);

	spin_lock_init(&wdt->lock);

	wdt->reg = of_iomap(pdev->dev.of_node, 0);
	if (!wdt->reg) {
		return -ENOMEM;
	}

	watchdog_init_timeout(wdt_dev, heartbeat, &pdev->dev);
	watchdog_set_nowayout(wdt_dev, nowayout);
	ret = watchdog_register_device(wdt_dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register watchdog device");
		iounmap(wdt->reg);
		return ret;
	}

	pr_info("Initial timeout %d sec%s\n",
		wdt_dev->timeout, nowayout ? ", nowayout" : "");
	return 0;
}

static int pegmatite_wdt_remove(struct platform_device *pdev)
{
	struct watchdog_device *wdt_dev = platform_get_drvdata(pdev);
	struct pegmatite_wdt_data *wdt = watchdog_get_drvdata(wdt_dev);

	pegmatite_wdt_stop(wdt_dev);
	watchdog_unregister_device(wdt_dev);
	iounmap(wdt->reg);

	return 0;
}

static void pegmatite_wdt_shutdown(struct platform_device *pdev)
{
	struct watchdog_device *wdt_dev = platform_get_drvdata(pdev);
	pegmatite_wdt_stop(wdt_dev);
}

static const struct of_device_id pegmatite_wdt_of_match_table[] = {
	{ .compatible = "marvell,pegmatite-wdt", },
	{},
};
MODULE_DEVICE_TABLE(of, pegmatite_wdt_of_match_table);

static struct platform_driver pegmatite_wdt_driver = {
	.probe		= pegmatite_wdt_probe,
	.remove		= pegmatite_wdt_remove,
	.shutdown	= pegmatite_wdt_shutdown,
	.driver		= {
		.owner	= THIS_MODULE,
		.name	= "pegmatite_wdt",
		.of_match_table = pegmatite_wdt_of_match_table,
	},
};

module_platform_driver(pegmatite_wdt_driver);

module_param(heartbeat, int, 0);
MODULE_PARM_DESC(heartbeat, "Initial watchdog heartbeat in seconds");

module_param(nowayout, bool, 0);
MODULE_PARM_DESC(nowayout, "Watchdog cannot be stopped once started (default="
				__MODULE_STRING(WATCHDOG_NOWAYOUT) ")");

MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:pegmatite_wdt");
