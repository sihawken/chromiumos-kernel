#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/of_platform.h>
#include <linux/remoteproc/mtk_scp.h>
#include <linux/slab.h>
#include <linux/smp.h>
#include <linux/time.h>
#include <linux/timekeeping.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#define SYNC_IPI_N_MAX_ROUND 20
#define SYNC_IPI_N_MAX_THREAD 8

struct sync_ipi_n_priv {
	struct device *dev;
	struct mtk_scp *scp;
	int ipi_id;
	int thread_id;
	struct timespec64 stats[SYNC_IPI_N_MAX_ROUND];
	struct work_struct work;
};

struct test_ipi_priv {
	struct device *dev;
	struct mtk_scp *scp;
	struct dentry *async_ipi_debugfs;

	struct dentry *sync_ipi_n_debugfs;
	int sync_ipi_n;
	struct timespec64 sync_ipi_n_stats[SYNC_IPI_N_MAX_THREAD][SYNC_IPI_N_MAX_ROUND];
};

static void test_ipi_ipi_handler(void *data, unsigned int len, void *p)
{
	struct test_ipi_priv *priv = p;

	dev_info(priv->dev, "%s\n", __func__);
}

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

void test_sync_ipi_n(struct work_struct *work)
{
	struct {
		int32_t ipi_id;
	} msg;
	struct sync_ipi_n_priv *priv =
		container_of(work, struct sync_ipi_n_priv, work);
	int i;
	struct timespec64 begin, end;

	msg.ipi_id = priv->ipi_id;

	for (i = 0; i < SYNC_IPI_N_MAX_ROUND; ++i) {
		ktime_get_ts64(&begin);
		scp_ipi_send(priv->scp, priv->ipi_id, &msg, sizeof(msg), 1000);
		ktime_get_ts64(&end);

		priv->stats[i] = timespec64_sub(end, begin);

		dev_info(priv->dev, "[%d@CPU%d] round %d, %d ns",
			 priv->thread_id, smp_processor_id(), i + 1,
			 priv->stats[i].tv_nsec);

		msleep(100);
	}
}

static ssize_t sync_ipi_n_debugfs_read(struct file *file, char __user *buf,
				    size_t count, loff_t *pos)
{
	struct test_ipi_priv *priv = file->private_data;
	char *buffer;
	const int size = PAGE_SIZE * 16;
	int n, ret;
	int i, k;

	buffer = kmalloc(size, GFP_KERNEL);
	if (!buffer)
		return -ENOMEM;

	n = 0;

	/* header */
	n += scnprintf(buffer + n, size - n, "%-8s", "Thread");
	for (i = 0; i < priv->sync_ipi_n; ++i)
		n += scnprintf(buffer + n, size - n, "%10d", i);
	n += scnprintf(buffer + n, size - n, "\n");

	/* records per round */
	for (k = 0; k < SYNC_IPI_N_MAX_ROUND; ++k) {
		n += scnprintf(buffer + n, size - n, "Round%-3d", k + 1);
		for (i = 0; i < priv->sync_ipi_n; ++i)
			n += scnprintf(buffer + n, size - n, "%10d",
				       priv->sync_ipi_n_stats[i][k].tv_nsec);
		n += scnprintf(buffer + n, size - n, "\n");
	}

	ret = simple_read_from_buffer(buf, count, pos, buffer, n);
	kfree(buffer);
	return ret;
}

static ssize_t sync_ipi_n_debugfs_write(
		struct file *file, const char __user *buf,
		size_t count, loff_t *pos)
{
	struct test_ipi_priv *priv = file->private_data;
	char input[256];
	uint32_t ipi_id, nr_threads;
	char *p, *id, *n;
	struct sync_ipi_n_priv *sync_ipi_n_privs;
	int i, k;
	int ret;

	if (count > sizeof(input))
		count = sizeof(input);

	memset(input, 0, sizeof(input));

	if (copy_from_user(input, buf, count)) {
		dev_err(priv->dev, "failed to copy_from_user\n");
		return -EFAULT;
	}

	p = input;
	id = strsep(&p, " ");
	n = strsep(&p, " ");
	if (!id || !n) {
		dev_err(priv->dev, "usage: ipi_id nr_threads\n");
		return -EINVAL;
	}

	(void)kstrtouint(id, 16, &ipi_id);
	(void)kstrtouint(n, 16, &nr_threads);

	dev_info(priv->dev, "IPI ID=%d nr_threads=%d\n", ipi_id, nr_threads);

	if (nr_threads <= 0 || nr_threads > SYNC_IPI_N_MAX_THREAD)
		return -EINVAL;

	ret = scp_ipi_register(priv->scp, ipi_id, test_ipi_ipi_handler,
			       priv->scp);
	if (ret) {
		dev_err(priv->dev, "failed to register IPI handler\n");
		return ret;
	}

	sync_ipi_n_privs = kcalloc(nr_threads,
				   sizeof(*sync_ipi_n_privs), GFP_KERNEL);
	if (!sync_ipi_n_privs) {
		ret = -ENOMEM;
		goto err;
	}

	for (i = 0; i < nr_threads; ++i) {
		INIT_WORK(&sync_ipi_n_privs[i].work, test_sync_ipi_n);

		sync_ipi_n_privs[i].dev = priv->dev;
		sync_ipi_n_privs[i].scp = priv->scp;
		sync_ipi_n_privs[i].ipi_id = ipi_id;
		sync_ipi_n_privs[i].thread_id = i;
	}

	for (i = 0; i < nr_threads; ++i)
		queue_work(system_unbound_wq, &sync_ipi_n_privs[i].work);

	while (1) {
		for (i = 0; i < nr_threads; ++i)
			if (work_busy(&sync_ipi_n_privs[i].work))
				break;
		if (i >= nr_threads)
			break;

		msleep(1000);
	}

	priv->sync_ipi_n = nr_threads;
	for (i = 0; i < nr_threads; ++i) {
		for (k = 0; k < SYNC_IPI_N_MAX_ROUND; ++k)
			priv->sync_ipi_n_stats[i][k] =
				sync_ipi_n_privs[i].stats[k];
	}

	kfree(sync_ipi_n_privs);
err:
	scp_ipi_unregister(priv->scp, ipi_id);

	return count;
}

static const struct file_operations sync_ipi_n_debugfs_ops = {
	.open = test_ipi_debugfs_open,
	.read = sync_ipi_n_debugfs_read,
	.write = sync_ipi_n_debugfs_write,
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

	priv->sync_ipi_n_debugfs = debugfs_create_file("test_sync_ipi_n",
					0666, NULL,
					priv, &sync_ipi_n_debugfs_ops);
	if (!priv->sync_ipi_n_debugfs) {
		dev_err(&pdev->dev, "failed to debugfs_create_file\n");
		return -EPERM;
	}

	return 0;
}

static int test_ipi_remove(struct platform_device *pdev)
{
	struct test_ipi_priv *priv = dev_get_drvdata(&pdev->dev);

	debugfs_remove(priv->async_ipi_debugfs);
	debugfs_remove(priv->sync_ipi_n_debugfs);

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
