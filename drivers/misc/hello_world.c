#include <linux/bug.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/uaccess.h>

#define DEVICE_NAME "hello_misc"
#define MAX_KERNEL_BUFFER_SIZE 1024
#define IOCTL_GET_SIZE 12345
#define IOCTL_ERASE 10101

struct device_data
{
    char data_buffer[MAX_KERNEL_BUFFER_SIZE];
    size_t bytes_stored;
};

static struct device_data *dev_data;

ssize_t kernel_module_read(struct file *file, char __user *user_buffer, size_t count, loff_t *ppos)
{
    struct device_data *data = file->private_data;
    ssize_t furthest_offset = data->bytes_stored;
    ssize_t offset = *ppos;
    ssize_t bytes_to_read = min((ssize_t) count, furthest_offset - offset);


    if (offset >= furthest_offset)
    {
        return -EINVAL;
    }

    pr_debug("kernel_read: file->private_data = %p, data = %p, data->data_buffer = '%s'\n",
            file->private_data, data, data->data_buffer);
    pr_debug("kernel_read: bytes_stored = %zu\n", data->bytes_stored);


    pr_debug("kernel_read: Requested %zu bytes, file position = %lld\n", count, *ppos);
    pr_debug("kernel_read: Current buffer content: '%s'\n", data->data_buffer);

    if (copy_to_user(user_buffer, data->data_buffer + *ppos, bytes_to_read))
    {
        return -EFAULT;
    }

    *ppos += bytes_to_read;

    WARN_ON(*ppos != data->bytes_stored);

    pr_debug("kernel_read: Read %zu bytes, new file position = %lld\n", bytes_to_read, *ppos);

    return bytes_to_read;
}

ssize_t kernel_module_write(struct file *file, const char __user *user_buffer, size_t count, loff_t *ppos)
{
    struct device_data *data = file->private_data;
    ssize_t write_offset = (ssize_t) *ppos;
    ssize_t bytes_to_write = min((ssize_t) count, (ssize_t) MAX_KERNEL_BUFFER_SIZE - write_offset);

    pr_debug("kernel_write: Received %zd bytes to write\n", count);
    pr_debug("kernel_write: ppos: %zd\n", *ppos);
    pr_debug("kernel_write: %zd bytes to write\n", bytes_to_write);
    pr_debug("kernel_write: Current buffer content: '%s'\n", data->data_buffer);
    pr_debug("kernel_write: write_offset: %zd\n", write_offset);

    if (write_offset < 0 || write_offset >= MAX_KERNEL_BUFFER_SIZE)
    {
        return -EINVAL;
    }

    if (!data)
    {
        return -EFAULT;
    }

    if (copy_from_user(data->data_buffer + write_offset, user_buffer, bytes_to_write))
    {
        bytes_to_write = -EFAULT;
    }
    else
    {
        data->bytes_stored = write_offset + bytes_to_write;
        *ppos += bytes_to_write;

        WARN_ON(*ppos != data->bytes_stored);
    }

    if (bytes_to_write >= 0)
    {
        pr_debug("kernel_write: Write successful, new buffer content: '%s'\n", data->data_buffer);
    }
    else
    {
        pr_err("kernel_write: Write failed (error %d)\n", (long long)bytes_to_write);
    }

    return bytes_to_write;
}

static int kernel_open(struct inode *inode, struct file *file)
{
    file->private_data = dev_data;
    pr_debug("kernel_open: Device opened.\n");

    return 0;
}

static int kernel_release(struct inode *inode, struct file *file)
{
    pr_debug("kernel_release: Device closed.\n");
    return 0;
}

static long kernel_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct device_data *data = file->private_data;

    pr_debug("kernel_ioctl: Entered ioctl handler\n");
    pr_debug("kernel_ioctl: cmd = %u\n", cmd);

    if (!data)
    {
        return -EFAULT;
    }

    switch (cmd)
    {
    case IOCTL_GET_SIZE:
        if (copy_to_user((size_t *)arg, &data->bytes_stored, sizeof(size_t)))
        {
            return -EFAULT;
        }
        break;
    case IOCTL_ERASE:
        data->bytes_stored = 0;
        break;
    default:
        pr_debug("ioctl: Invalid command (or just opened?)\n");
        return -ENOTTY;
    }

    return 0;
}

EXPORT_SYMBOL(kernel_ioctl);

static const struct file_operations kernel_fops =
{
    .owner          = THIS_MODULE,
    .read           = kernel_module_read,
    .write          = kernel_module_write,
    .open           = kernel_open,
    .release        = kernel_release,
    .unlocked_ioctl = kernel_ioctl,
};

static struct miscdevice kernel_device =
{
    .minor = MISC_DYNAMIC_MINOR,
    .name  = DEVICE_NAME,
    .fops  = &kernel_fops,
};

static int __init kernel_init(void)
{
    int ret;

    dev_data = kmalloc(sizeof(struct device_data), GFP_KERNEL);
    if (!dev_data)
    {
        pr_err("Failed to allocate memory for dev_data\n");
        return -ENOMEM;
    }
    memset(dev_data, 0, sizeof(*dev_data));
    strcpy(dev_data->data_buffer, "oh hai");
    dev_data->bytes_stored = strlen(dev_data->data_buffer) + 1;

    ret = misc_register(&kernel_device);
    if (ret)
    {
        pr_err("Failed to register %s device\n", DEVICE_NAME);
        kfree(dev_data);
        return ret;
    }

    pr_debug("kernel_init: dev_data = %p\n", dev_data);
    pr_debug("kernel_init: bytes_stored = %zu\n", dev_data->bytes_stored);

    pr_debug("kernel_init: Initializing module and device registered.\n");

    return 0;
}

static void __exit kernel_exit(void)
{
    misc_deregister(&kernel_device);
    pr_debug("%s device unregistered\n", DEVICE_NAME);

    kfree(dev_data);
}

module_init(kernel_init);
module_exit(kernel_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kazimierz Wojciechowski");
MODULE_DESCRIPTION("Hello World misc device kernel module");