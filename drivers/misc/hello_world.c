#include <linux/module.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/cdev.h>

#define KERNEL_MODULE_DEVICE_NAME "hello_misc"
#define MAX_KERNEL_BUFFER_SIZE 1024
#define MY_IOCTL_REVERSE_READ 12345

struct kernel_module_data {
    char data_buffer[MAX_KERNEL_BUFFER_SIZE];
    size_t bytes_stored;
    struct cdev cdev;
};

static struct kernel_module_data global_data;
static bool read_in_reverse = false;

static ssize_t kernel_module_read(struct file *file, char __user *user_buffer, size_t count, loff_t *file_position) {
    struct kernel_module_data *data = file->private_data;
    size_t bytes_to_read;

    pr_info("kernel_module_read: file->private_data = %p, data = %p, data->data_buffer = '%s'\n",
            file->private_data, data, data->data_buffer);
    pr_info("kernel_module_read: bytes_stored = %zu\n", data->bytes_stored);

    bytes_to_read = max((size_t) 0, min(count, data->bytes_stored - *file_position));

    pr_info("kernel_module_read: Requested %zu bytes, file position = %lld\n", count, *file_position);
    pr_info("kernel_module_read: Current buffer content: '%s'\n", data->data_buffer);
    pr_info("kernel_module_read: read_in_reverse = %s\n", read_in_reverse ? "true" : "false"); 

    if (read_in_reverse) {
        size_t source_index = data->bytes_stored - 1 - *file_position - 1;// start from first non \0 byte from the end
        size_t dest_index = 0; 
        while (dest_index < bytes_to_read && source_index >= 0) {
            pr_info("kernel_module_read: copying char: '%c'\n", data->data_buffer[source_index]);
            if (copy_to_user(user_buffer + dest_index, &data->data_buffer[source_index], 1)) {
                return -EFAULT;
            }
            source_index--;
            dest_index++;
        }

        // null-terminate the user buffer if there's space
        pr_info("kernel_module_read: adding null byte! dest_index: %zu count: %zu", dest_index, bytes_to_read); 
        if (copy_to_user(user_buffer + min(dest_index, bytes_to_read - 1), "", 1)) {
            return -EFAULT;
        }
    } else {
        if (copy_to_user(user_buffer, data->data_buffer + *file_position, bytes_to_read)) {
            return -EFAULT;
        }
    }

    *file_position += bytes_to_read;

    pr_info("kernel_module_read: Read %zu bytes, new file position = %lld\n", bytes_to_read, *file_position);

    return bytes_to_read;
}


static ssize_t kernel_module_write(struct file *file, const char __user *user_buffer, size_t count, loff_t *file_position) {
    struct kernel_module_data *data = file->private_data;
    size_t bytes_to_write;
    size_t woffset;

    bytes_to_write = min(count, MAX_KERNEL_BUFFER_SIZE - data->bytes_stored);

    woffset = (size_t) max(0, min((int)*file_position, (int)(MAX_KERNEL_BUFFER_SIZE - (bytes_to_write + 1))));

    pr_info("kernel_module_write: Received %zu bytes to write\n", (int)count);
    pr_info("kernel_module_write: file_position: %zu\n", (int)*file_position);
    pr_info("kernel_module_write: %zu bytes to write\n", bytes_to_write);
    pr_info("kernel_module_write: Current buffer content: '%s'\n", data->data_buffer);

    if (copy_from_user(data->data_buffer + woffset, user_buffer, bytes_to_write)) {
        bytes_to_write = -EFAULT;
    } else {
        data->bytes_stored = woffset + (bytes_to_write + 1);
        data->data_buffer[data->bytes_stored - 1] = '\0';
        *file_position += bytes_to_write + 1;
    }

    if (bytes_to_write >= 0) {
        pr_info("kernel_module_write: Write successful, new buffer content: '%s'\n", data->data_buffer);
    } else {
        pr_err("kernel_module_write: Write failed (error %d)\n", (int)bytes_to_write);
    }

    return bytes_to_write;
}


static int kernel_module_open(struct inode *inode, struct file *file) {
    file->private_data = &global_data;
    pr_info("kernel_module_open: Device opened.\n");

    return 0;
}

static int kernel_module_release(struct inode *inode, struct file *file) {
    pr_info("kernel_module_release: Device closed.\n");
    return 0;
}


static long hello_ioctl(struct file *file, unsigned int cmd, unsigned long arg) {
    int ret = 0;

    pr_info("hello_ioctl: Entered ioctl handler\n");
    pr_info("hello_ioctl: cmd = %u\n", cmd);
    pr_info("ioctl: Only valid case: %u\n", MY_IOCTL_REVERSE_READ);

    switch (cmd) {
        case MY_IOCTL_REVERSE_READ:
            read_in_reverse = !read_in_reverse;
            pr_info("hello_ioctl: Toggled read_in_reverse to %s\n", read_in_reverse ? "true" : "false");
            ret = 1 + (int)read_in_reverse;
            break;
        default:
            ret = -ENOTTY; 
            pr_info("ioctl: Invalid command (or just opened?)\n");
    }

    return ret;
}


EXPORT_SYMBOL(hello_ioctl);


static const struct file_operations kernel_module_fops = {
    .owner          = THIS_MODULE,
    .read           = kernel_module_read,
    .write          = kernel_module_write,
    .open           = kernel_module_open,
    .release        = kernel_module_release,
    .unlocked_ioctl = hello_ioctl, 
};

// Misc device structure
static struct miscdevice kernel_module_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = KERNEL_MODULE_DEVICE_NAME,
    .fops = &kernel_module_fops,
};



static int __init kernel_module_init(void) {
    int ret;

    memset(&global_data, 0, sizeof(global_data));
    strcpy(global_data.data_buffer, "oh hai");
    global_data.bytes_stored = strlen(global_data.data_buffer) + 1;

    ret = misc_register(&kernel_module_device);
    if (ret) {
        pr_err("Failed to register %s device\n", KERNEL_MODULE_DEVICE_NAME);
        return ret;
    }

    pr_info("kernel_module_open: global_data = %p\n", global_data);
    pr_info("kernel_module_open: bytes_stored = %zu\n", global_data.bytes_stored);

    pr_info("kernel_module_init: Initializing module and device registered.\n");
    return 0;
}



static void __exit kernel_module_exit(void) {
    misc_deregister(&kernel_module_device);
    pr_info("%s device unregistered\n", KERNEL_MODULE_DEVICE_NAME);
}

module_init(kernel_module_init);
module_exit(kernel_module_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kazimierz Wojciechowski");
MODULE_DESCRIPTION("Hello World misc device kernel module (with write)");