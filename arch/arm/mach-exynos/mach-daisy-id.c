/* mach-daisy-id module
 *
 * Copyright (C) 2012 Chromium OS authors
 *	http://www.chromium.org/chromiumos
 *
 * Based on S3C24XX/S3C64XX ADC hwmon driver.
 * Portions Copyright (C) 2005, 2008, 2009 Simtec Electronics
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
*/

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/init.h>
#include <linux/err.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>	/* for struct device_attribute, etc */

#include <plat/adc.h>

/**
 * struct daisy_adc - ADC client information
 * @lock: Access lock to serialise the conversions.
 * @client: The client we registered with the S3C ADC core.
 * @attr: The holders for the channel attributes.
*/
struct daisy_adc {
	struct mutex		lock;
	struct s3c_adc_client	*client;
	u8 channel;
};

static struct platform_device *daisy_id_pdev;

/**
 * daisy_id_show - show a channel output.
 * @dev: The device that the attribute belongs to.
 * @attr: The attribute being read.
 * @buf: The result buffer.
 *
 * This show function possible
 * ADC channel.
 */
static ssize_t daisy_id_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct daisy_adc *adc = platform_get_drvdata(to_platform_device(dev));
	int ret;

	ret = mutex_lock_interruptible(&adc->lock);
	if (ret < 0)
		return ret;

	dev_dbg(dev, "reading channel %d\n", adc->channel);

	ret = s3c_adc_read(adc->client, adc->channel);
	mutex_unlock(&adc->lock);

	if (ret < 0)
		return ret;

	/* assuming 12 bits, we want 8 ranges (ie top 3 bits) */
	return  snprintf(buf, PAGE_SIZE, "%d\n", ret);
}

/* generates dev_attr_daisy_id_attr */
DEVICE_ATTR(daisy_id_attr, S_IRUGO, daisy_id_show, NULL);

/**
 * daisy_id_probe - device probe entry.
 * @pdev: The device being probed.
*/
static int __devinit daisy_id_probe(struct platform_device *pdev)
{
	struct daisy_adc *adc;
	int ret;

/* TODO(GGG): determine platform is daisy (or relatives) and exit if not */
printk(KERN_ERR "daisy_id: probing {%s, %d}\n", pdev->name, pdev->id);

	adc = kzalloc(sizeof(struct daisy_adc), GFP_KERNEL);
	if (adc == NULL) {
		dev_err(&pdev->dev, "no memory\n");
		return -ENOMEM;
	}

	platform_set_drvdata(pdev, adc);
	mutex_init(&adc->lock);

	/* Register with the core ADC driver. */
	adc->client = s3c_adc_register(pdev, NULL, NULL, 0);
	if (IS_ERR(adc->client)) {
		dev_err(&pdev->dev, "cannot register daisy_adc\n");
		ret = PTR_ERR(adc->client);
printk(KERN_ERR "daisy_id: s3C_adc_register failed %d\n", ret);
		goto err_mem;
	}

printk(KERN_ERR "daisy_id: registered with adc!\n");

	adc->channel = 7;	/* Use channel 7 of ADC0 */

	ret = device_create_file(&pdev->dev, &dev_attr_daisy_id_attr);
	if (!ret)
		return 0;

printk(KERN_ERR "daisy_id: device_create failed %d\n", ret);
	/* sysfs call failed. clean up. */
	s3c_adc_release(adc->client);

 err_mem:
	kfree(adc);
	return ret;
}

static int __devexit daisy_id_remove(struct platform_device *pdev)
{
	struct daisy_adc *adc = platform_get_drvdata(pdev);

	device_remove_file(&pdev->dev, &dev_attr_daisy_id_attr);
	s3c_adc_release(adc->client);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id daisy_id_match[] = {
	{
		.compatible = "samsung,exynos5-adc",
		.data = NULL,
	},
	{},
};
MODULE_DEVICE_TABLE(of, daisy_id_match);
#else
#define  daisy_id_match NULL
#endif

static struct platform_driver daisy_id = {
	.driver	= {
		.name		= "mach-daisy-id",
		.owner		= THIS_MODULE,
		.of_match_table = daisy_id_match,
	},
	.probe		= daisy_id_probe,
	.remove		= __devexit_p(daisy_id_remove),
};


static int __init daisy_id_init(void)
{

	daisy_id_pdev = platform_device_register_simple("samsung,daisy-id",
								-1, NULL, 0);
	if (IS_ERR(daisy_id_pdev))
		return PTR_ERR(daisy_id_pdev);

	return platform_driver_register(&daisy_id);
}

module_init(daisy_id_init);

static void __exit daisy_id_exit(void)
{
	platform_driver_unregister(&daisy_id);
	platform_device_unregister(daisy_id_pdev);
	daisy_id_pdev = NULL;
}

module_exit(daisy_id_exit);

MODULE_AUTHOR("Grant Grundler <grundler@chromium.org>");
MODULE_DESCRIPTION("show Exynos5 Production Build Identifier");
MODULE_LICENSE("GPL v2");
MODULE_VERSION("1.01");
