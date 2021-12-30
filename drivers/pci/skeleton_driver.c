/* pci device present in betty vm:
USB controller [0c03]: Intel Corporation 82371SB PIIX3 USB [Natoma/Triton II]
[8086:7020]
*/
// TODO: Add license
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kdev_t.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/uaccess.h>

#define DRIVER_NAME "skeleton_pci_driver"
#define MESSAGE "hello\n"

dev_t dev = 0;
static struct class* dev_class;

struct device_data {
  struct cdev cdev;
  char buffer[20];
  size_t size;
  wait_queue_head_t wq;
  int flag;
  atomic_t access;
};

static struct device_data chr_dev;

static struct pci_device_id skeleton_driver_id_table[] = {{
    0,
}};

MODULE_DEVICE_TABLE(pci, skeleton_driver_id_table);

static int skeleton_driver_probe(struct pci_dev* pdev,
                                 const struct pci_device_id* ent) {
  int err;

  err = pci_enable_device(pdev);

  if (err) {
    return err;
  }
  return 0;
}

static void skeleton_driver_remove(struct pci_dev* pdev) {
  pci_disable_device(pdev);
}

static struct pci_driver skeleton_driver = {
    .name = DRIVER_NAME,
    .id_table = skeleton_driver_id_table,
    .probe = skeleton_driver_probe,
    .remove = skeleton_driver_remove};

static int skeleton_driver_open(struct inode* inode, struct file* file) {
  struct device_data* data;
  data = container_of(inode->i_cdev, struct device_data, cdev);

  file->private_data = data;

  if (atomic_cmpxchg(&data->access, 0, 1) != 0) {
    return -EBUSY;
  }

  printk(KERN_INFO "%s", __func__);
  return 0;
}

static int skeleton_driver_release(struct inode* inode, struct file* file) {
  struct device_data* data = (struct device_data*)file->private_data;

  atomic_set(&data->access, 0);
  printk(KERN_INFO "%s", __func__);
  return 0;
}

static ssize_t skeleton_driver_read(struct file* file,
                                    char __user* user_buffer,
                                    size_t size,
                                    loff_t* offset) {
  struct device_data* data = (struct device_data*)file->private_data;
  size_t to_read;

  to_read = (size > data->size - *offset) ? (data->size - *offset) : size;
  if (copy_to_user(user_buffer, data->buffer + *offset, to_read) != 0)
    return -EFAULT;
  *offset += to_read;
  printk(KERN_INFO "%s", __func__);
  return to_read;
}

static struct file_operations skeleton_driver_fops = {
    .owner = THIS_MODULE,
    .open = skeleton_driver_open,
    .release = skeleton_driver_release,
    .read = skeleton_driver_read,
    // .write = skeleton_driver_write,
    // .unlocked_ioctl = skeleton_driver_ioctl,
};

static int __init skeleton_driver_init(void) {
  printk(KERN_INFO "Skeleton driver: driver_init");

  if ((alloc_chrdev_region(&dev, 0, 1, "my_chr_Dev")) < 0) {
    printk(KERN_ERR "%s: major and minor could not be allocated", __func__);
    return -1;
  }
  printk(KERN_INFO "%s: Major = %d Minor = %d \n", __func__, MAJOR(dev),
         MINOR(dev));

  if ((dev_class = class_create(THIS_MODULE, "my_chr_class")) == NULL) {
    printk(KERN_ERR "Cannot create the struct class for device\n");
    goto r_class;
  }
  if ((device_create(dev_class, NULL, dev, NULL, "my_chr_device")) == NULL) {
    printk(KERN_ERR "Cannot create the character device\n");
    goto r_device;
  }

  cdev_init(&chr_dev.cdev, &skeleton_driver_fops);
  cdev_add(&chr_dev.cdev, dev, 1);

  memcpy(chr_dev.buffer, MESSAGE, sizeof(MESSAGE));
  chr_dev.size = sizeof(MESSAGE);

  printk(KERN_INFO "%s: Kernel module inserted", __func__);
  return 0;
r_device:
  class_destroy(dev_class);
r_class:
  unregister_chrdev_region(dev, 1);
  return -1;
  return pci_register_driver(&skeleton_driver);

  return 0;
}

static void __exit skeleton_driver_exit(void) {
  printk(KERN_INFO "%s: Goodbye", __func__);
  device_destroy(dev_class, dev);
  class_unregister(dev_class);
  class_destroy(dev_class);
  unregister_chrdev_region(dev, 1);
  pci_unregister_driver(&skeleton_driver);
}

module_init(skeleton_driver_init);
module_exit(skeleton_driver_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Rachel Schroder <rschroder@google.com>");
MODULE_DESCRIPTION("Skeleton PCI driver");
MODULE_VERSION("0.1");