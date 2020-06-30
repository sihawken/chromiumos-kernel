#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/of_platform.h>
#include <linux/remoteproc/mtk_scp.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

struct test_ipi_priv {
	struct device *dev;
	struct mtk_scp *scp;
	struct dentry *async_ipi_debugfs;
};

static int test_ipi_debugfs_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t test_ipi_debugfs_read(struct file *file, char __user *buf,
				    size_t count, loff_t *pos)
{
	return 0;
}

static ssize_t async_ipi_debugfs_write(struct file *file, const char __user *buf,
				     size_t count, loff_t *pos)
{
	struct test_ipi_priv *priv = file->private_data;
	char input[256];
	struct {
		int32_t ipi_id;
	} msg;

	if (count > sizeof(input))
		count = sizeof(input);

	memset(input, 0, sizeof(input));

	if (copy_from_user(input, buf, count)) {
		dev_err(priv->dev, "failed to copy_from_user\n");
		return -EFAULT;
	}

	(void)kstrtouint(input, 16, &msg.ipi_id);

	dev_info(priv->dev, "IPI ID=%d\n", msg.ipi_id);

	scp_ipi_send(priv->scp, msg.ipi_id, &msg, sizeof(msg), 0);

	return count;
}

static const struct file_operations async_ipi_debugfs_ops = {
	.open = test_ipi_debugfs_open,
	.read = test_ipi_debugfs_read,
	.write = async_ipi_debugfs_write,
};

static int test_ipi_probe(struct platform_device *pdev)
{
	struct test_ipi_priv *priv;

	priv = devm_kmalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->dev = &pdev->dev;
	dev_set_drvdata(&pdev->dev, priv);

	priv->scp = scp_get(pdev);
	if (!priv->scp) {
		dev_err(&pdev->dev, "failed to get scp device\n");
		return -ENODEV;
	}

	priv->async_ipi_debugfs = debugfs_create_file("test_async_ipi",
					0666, NULL,
					priv, &async_ipi_debugfs_ops);
	if (!priv->async_ipi_debugfs) {
		dev_err(&pdev->dev, "failed to debugfs_create_file\n");
		return -EPERM;
	}

	return 0;
}

static int test_ipi_remove(struct platform_device *pdev)
{
	struct test_ipi_priv *priv = dev_get_drvdata(&pdev->dev);

	debugfs_remove(priv->async_ipi_debugfs);

	return 0;
}

static const struct of_device_id test_ipi_of_ids[] = {
	{ .compatible = "mediatek,test-ipi", },
	{}
};
MODULE_DEVICE_TABLE(of, test_ipi_of_ids);

static struct platform_driver test_ipi_driver = {
	.probe = test_ipi_probe,
	.remove = test_ipi_remove,
	.driver = {
		.name = "test_ipi",
		.of_match_table = of_match_ptr(test_ipi_of_ids),
	},
};
module_platform_driver(test_ipi_driver);

MODULE_VERSION("0.0.1");
MODULE_LICENSE("GPL v2");
