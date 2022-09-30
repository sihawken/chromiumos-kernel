// I2C driver using bitbanging, with support for read-wedging
#include <linux/completion.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c-algo-bit.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/i2c-gpio.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

struct i2c_gpio_private_data {
	struct gpio_desc *sda;
	struct gpio_desc *scl;
	struct i2c_adapter adap;
	struct i2c_algo_bit_data bit_data;
	struct i2c_gpio_platform_data pdata;
	struct dentry *debug_dir;
};

#define AS_PRIVATE(data) ((struct i2c_gpio_private_data *)(data))

static void i2c_gpio_setsda_val(void *data, int state)
{
	gpiod_set_value_cansleep(AS_PRIVATE(data)->sda, state);
}

static void i2c_gpio_setscl_val(void *data, int state)
{
	gpiod_set_value_cansleep(AS_PRIVATE(data)->scl, state);
}

static int i2c_gpio_getsda(void *data)
{
	return gpiod_get_value_cansleep(AS_PRIVATE(data)->sda);
}

static int i2c_gpio_getscl(void *data)
{
	return gpiod_get_value_cansleep(AS_PRIVATE(data)->scl);
}

static int fops_read_wedge_set(void *data, u64 addr)
{
	struct i2c_gpio_private_data *priv = data;

	if (addr == 0) {
		priv->bit_data.read_wedge_mode = WEDGE_MODE_NONE;
	} else if (addr == 1) {
		priv->bit_data.read_wedge_mode = WEDGE_MODE_SPIN;
	} else if (addr == 2) {
		priv->bit_data.read_wedge_mode = WEDGE_MODE_PANIC;
	} else {
		return -EINVAL;
	}
	return 0;
}
DEFINE_DEBUGFS_ATTRIBUTE(fops_read_wedge, NULL, fops_read_wedge_set, "%llu\n");

static struct dentry *i2c_gpio_debug_dir;

static void i2c_gpio_fault_injector_init(struct platform_device *pdev)
{
	struct i2c_gpio_private_data *priv = platform_get_drvdata(pdev);

	if (!i2c_gpio_debug_dir) {
		i2c_gpio_debug_dir = debugfs_create_dir("i2c-fault-injector", NULL);
		if (!i2c_gpio_debug_dir)
			return;
	}

	priv->debug_dir = debugfs_create_dir(pdev->name, i2c_gpio_debug_dir);
	if (!priv->debug_dir)
		return;

	debugfs_create_file_unsafe("read_wedge", 0200, priv->debug_dir,
				   priv, &fops_read_wedge);
}

static void i2c_gpio_fault_injector_exit(struct platform_device *pdev)
{
	struct i2c_gpio_private_data *priv = platform_get_drvdata(pdev);

	debugfs_remove_recursive(priv->debug_dir);
}

static struct gpio_desc *i2c_gpio_get_desc(struct device *dev, const char *name)
{
	return devm_gpiod_get(dev, name, GPIOD_OUT_HIGH_OPEN_DRAIN);
}

static int i2c_gpio_probe(struct platform_device *pdev)
{
	struct i2c_gpio_private_data *priv;
	struct i2c_gpio_platform_data *pdata;
	struct i2c_algo_bit_data *bit_data;
	struct i2c_adapter *adap;
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	adap = &priv->adap;
	bit_data = &priv->bit_data;
	pdata = &priv->pdata;

	priv->sda = i2c_gpio_get_desc(dev, "sda");
	if (IS_ERR(priv->sda))
		return PTR_ERR(priv->sda);

	priv->scl = i2c_gpio_get_desc(dev, "scl");
	if (IS_ERR(priv->scl))
		return PTR_ERR(priv->scl);

	if (gpiod_cansleep(priv->sda) || gpiod_cansleep(priv->scl))
		dev_warn(dev, "Slow GPIO pins might wreak havoc into I2C/SMBus bus timing");
	else
		bit_data->can_do_atomic = true;

	bit_data->setsda = i2c_gpio_setsda_val;
	bit_data->setscl = i2c_gpio_setscl_val;

	bit_data->getscl = i2c_gpio_getscl;
	bit_data->getsda = i2c_gpio_getsda;

	bit_data->udelay = 5;			/* 100 kHz */
	bit_data->timeout = HZ / 10;	/* 100 ms */

	bit_data->data = priv;

	adap->owner = THIS_MODULE;
	strlcpy(adap->name, dev_name(dev), sizeof(adap->name));

	adap->algo_data = bit_data;
	adap->class = I2C_CLASS_HWMON | I2C_CLASS_SPD;
	adap->dev.parent = dev;
	adap->dev.of_node = np;

	adap->nr = pdev->id;
	ret = i2c_bit_add_numbered_bus(adap);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, priv);

	i2c_gpio_fault_injector_init(pdev);

	return 0;
}

static int i2c_gpio_remove(struct platform_device *pdev)
{
	struct i2c_gpio_private_data *priv;
	struct i2c_adapter *adap;

	i2c_gpio_fault_injector_exit(pdev);

	priv = platform_get_drvdata(pdev);
	adap = &priv->adap;

	i2c_del_adapter(adap);

	return 0;
}

#if defined(CONFIG_OF)
static const struct of_device_id i2c_gpio_dt_ids[] = {
	{ .compatible = "qcom,qcom-i2c-gpio" },
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(of, i2c_gpio_dt_ids);
#endif

static struct platform_driver i2c_gpio_driver = {
	.driver		= {
		.name	= "qcom-i2c-gpio",
		.of_match_table	= of_match_ptr(i2c_gpio_dt_ids),
	},
	.probe		= i2c_gpio_probe,
	.remove		= i2c_gpio_remove,
};

static int __init i2c_gpio_init(void)
{
	int ret;

	ret = platform_driver_register(&i2c_gpio_driver);
	if (ret)
		printk(KERN_ERR "i2c-gpio: probe failed: %d\n", ret);

	return ret;
}
subsys_initcall(i2c_gpio_init);

static void __exit i2c_gpio_exit(void)
{
	platform_driver_unregister(&i2c_gpio_driver);
}
module_exit(i2c_gpio_exit);

MODULE_AUTHOR("Joseph S. Barrera III (joebar@chromium.org)");
MODULE_DESCRIPTION("I2C driver using bitbanging, with support for read-wedging");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:qcom-i2c-gpio");
