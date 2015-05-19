#include <linux/fs.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>

#include <linux/of.h>
#include <linux/of_device.h>

#include <linux/slab.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>

#include <linux/clk.h>

#define DRIVER_NAME "clock_test"
#define plat_dev(pdev)  ((struct device *)(&pdev->dev))

struct clocks {
	struct platform_device * pdev;
	struct clk *test1;
	struct clk *test2;
};

static ssize_t test_write(struct file *file, const char __user *buf,
			  size_t count, loff_t *ppos)
{
	int ret;
	int test_rate;
	char kbuf[10];
	struct clk *test = ((struct seq_file *)file->private_data)->private;

	if (copy_from_user(kbuf, buf, count))
		return -EFAULT;
	if (sscanf(kbuf, "%d", &test_rate) != 1)
		return -EINVAL;

	ret = clk_set_rate(test, test_rate);
	if (ret < 0)
		printk("-----------[clock_rate] : set_rate failed %d.\n", ret);

	printk("------------- [clock_rate] : set test <%d>.\n", test_rate);
	clk_prepare_enable(test);

	return count;
}

static ssize_t test_read(struct seq_file *s, void *v)
{
	int test_rate;
	struct clk *test = s->private;

	test_rate = clk_get_rate(test);
	printk("------------- test clock rate <%d>.\n", test_rate);

	return 0;
}

static int test_open(struct inode *inode, struct file *file)
{
	struct clk *test = inode->i_private; 

	return single_open(file, test_read, test);
}

static const struct file_operations test_fops = {
	.owner = THIS_MODULE,
	.open = test_open,
	.read = seq_read,
	.write = test_write,
	.llseek = seq_lseek,
	.release = single_release,
};

static int clock_test_probe(struct platform_device *pdev)
{
	int ret;
	struct clocks * clks;
	struct dentry * debugfs_dir;

	clks = kmalloc(sizeof(struct clocks), GFP_KERNEL);
	if (IS_ERR(clks)) {
		dev_err(plat_dev(pdev), "no space for clocks.\n");
		return -EFAULT;
	}

	debugfs_dir = debugfs_create_dir("clock_test", NULL);
	if (IS_ERR(debugfs_dir)) {
		dev_err(plat_dev(pdev), "failed to create debugfs dir!\n");
	}
	platform_set_drvdata(pdev, debugfs_dir);

	/* test1 enable */
	clks->test1 = devm_clk_get(plat_dev(pdev), "clk_test1");
	if (IS_ERR(clks->test1)) {
		dev_err(plat_dev(pdev), "Can't retrieve test 1 clock.\n");
		return PTR_ERR(clks->test1);
	}
	
	/* test2 test */
	clks->test2 = devm_clk_get(plat_dev(pdev), "clk_test2");
	if (IS_ERR(clks->test2)) {
		dev_err(plat_dev(pdev), "Can't retrieve test 2 clock.\n");
		return PTR_ERR(clks->test2);
	}

	clks->pdev = pdev;
	debugfs_create_file("test1", S_IRUSR, debugfs_dir, clks->test1, &test_fops);
	debugfs_create_file("test2", S_IRUSR, debugfs_dir, clks->test2, &test_fops);
	dev_info(plat_dev(pdev), "probe success.\n");

	return 0;
}

static int clock_test_remove(struct platform_device *pdev)
{
	struct dentry *debugfs_dir;

	debugfs_dir = platform_get_drvdata(pdev);
	if (IS_ERR(debugfs_dir)) {
		dev_err(plat_dev(pdev), "no debugfs dir.\n");
		return 0;
	}

	debugfs_remove(debugfs_dir);
	return 0;
}

static void clock_test_shutdown(struct platform_device *pdev)
{
	
}

static const struct of_device_id clock_test_dt_ids[] = {
	{.compatible = "rockchip,clock_test",},
	{}
};

struct platform_driver clock_test_driver = {
	.probe = clock_test_probe,
	.remove = clock_test_remove,
	.driver = {
		.name = DRIVER_NAME,
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(clock_test_dt_ids),
		},
	.shutdown = clock_test_shutdown,
};


static int clock_test_init(void)
{
	int ret;

	ret = platform_driver_register(&clock_test_driver);
	return ret;
}

static void clock_test_exit(void)
{
	platform_driver_unregister(&clock_test_driver);
}

device_initcall_sync(clock_test_init);
module_exit(clock_test_exit);

MODULE_AUTHOR("YangKuan <ykk@rock-chips.com>");
MODULE_DESCRIPTION("MClock Test Driver");
MODULE_LICENSE("GPL v2");
