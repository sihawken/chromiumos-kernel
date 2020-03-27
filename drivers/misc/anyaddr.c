#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

struct dentry *debugfs;

static int anyaddr_debugfs_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t anyaddr_debugfs_read(struct file *file, char __user *buf,
				    size_t count, loff_t *pos)
{
	return 0;
}

static uint64_t _map(uint64_t addr, uint32_t len, uint32_t *offset)
{
	*offset = addr % PAGE_SIZE;
	addr -= *offset;

	if (len < PAGE_SIZE)
		len = PAGE_SIZE;

	return (uint64_t)ioremap_wc(addr, len);
}

static void _unmap(uint64_t mapped_addr)
{
	iounmap((void *)mapped_addr);
}

static void handle_read(char cmd[256])
{
	uint64_t addr, mapped_addr;
	uint32_t offset, value;

	printk(KERN_INFO "%s\n", __func__);

	(void)kstrtoull(cmd, 16, &addr);

	mapped_addr = _map(addr, 0, &offset);
	if (!mapped_addr) {
		printk(KERN_ERR "failed to _map\n");
		return;
	}

	value = readl((void *)(mapped_addr + offset));

	printk(KERN_ERR "%#16x=%#8x\n", addr, value);

	_unmap(mapped_addr);
}

static void handle_read_range(char cmd[256])
{
	char *p = cmd, *k, *v;
	uint64_t addr, mapped_addr;
	uint32_t offset, value, len, i;

	printk(KERN_INFO "%s\n", __func__);

	k = strsep(&p, " \n");
	v = strsep(&p, " \n");
	(void)kstrtoull(k, 16, &addr);
	(void)kstrtouint(v, 16, &len);

	mapped_addr = _map(addr, 0, &offset);
	if (!mapped_addr) {
		printk(KERN_ERR "failed to _map\n");
		return;
	}

	for (i = 0; i < len; i += 4) {
		value = readl((void *)(mapped_addr + offset + i));
		printk(KERN_ERR "%#16x=%#8x\n", addr + i, value);
	}

	_unmap(mapped_addr);
}

static void handle_write(char cmd[256])
{
	char *p = cmd, *k, *v;
	uint64_t addr, mapped_addr;
	uint32_t offset, value;

	printk(KERN_INFO "%s\n", __func__);

	k = strsep(&p, "=\n");
	v = strsep(&p, "=\n");
	(void)kstrtoull(k, 16, &addr);
	(void)kstrtouint(v, 16, &value);

	mapped_addr = _map(addr, 0, &offset);
	if (!mapped_addr) {
		printk(KERN_ERR "failed to _map\n");
		return;
	}

	writel(value, (void *)(mapped_addr + offset));

	_unmap(mapped_addr);
}

static ssize_t anyaddr_debugfs_write(struct file *file, const char __user *buf,
				     size_t count, loff_t *pos)
{
	char input[256];
	enum {
		READ_MODE,
		READ_RANGE_MODE,
		WRITE_MODE,
	} mode = READ_MODE;
	int i;

	if (count > sizeof(input))
		count = sizeof(input);

	memset(input, 0, sizeof(input));

	if (copy_from_user(input, buf, count)) {
		printk(KERN_ERR "failed to copy_from_user\n", __func__);
		return -EFAULT;
	}

	for (i = 0; i < sizeof(input); ++i) {
		if (input[i] == '=') {
			mode = WRITE_MODE;
			break;
		} else if (input[i] == ' ') {
			mode = READ_RANGE_MODE;
			break;
		}
	}

	switch (mode) {
	case READ_MODE:
		handle_read(input);
		break;
	case READ_RANGE_MODE:
		handle_read_range(input);
		break;
	case WRITE_MODE:
		handle_write(input);
		break;
	default:
		break;
	}

	return count;
}

static const struct file_operations anyaddr_debugfs_ops = {
	.open = anyaddr_debugfs_open,
	.read = anyaddr_debugfs_read,
	.write = anyaddr_debugfs_write,
};

static int __init anyaddr_init(void)
{
	debugfs = debugfs_create_file("anyaddr", 0666, NULL,
				      NULL, &anyaddr_debugfs_ops);
	if (!debugfs) {
		printk(KERN_ERR "failed to debugfs_create_file\n");
		return -EPERM;
	}

	return 0;
}

static void __exit anyaddr_exit(void)
{
	debugfs_remove(debugfs);
}

MODULE_VERSION("0.0.1");
MODULE_LICENSE("GPL v2");

module_init(anyaddr_init);
module_exit(anyaddr_exit);
