
// TODO: Add license
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kdev_t.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/uaccess.h>

#define MODULE_NAME "skeleton_pci_driver"
#define MESSAGE "hello\n"
#define DEVICE_DATA(file) ((struct device_data*)file->private_data)
#define MAJOR_NUMBER 0
#define MINOR_NUMBER 0

dev_t dev = 0;

struct device_data {
  struct cdev cdev;
  char buffer[20];
  size_t size;
};

struct skeleton_driver_priv {
  u8 __iomem* hwmem;
};

static struct device_data chr_dev;
static struct class* chrdev_class = NULL;

static int device_open = 0;
static struct pci_device_id skeleton_driver_id_table[] = {
    {PCI_DEVICE(0x1022, 0x790e)},
    {
        0,
    }};

MODULE_DEVICE_TABLE(pci, skeleton_driver_id_table);

static int skeleton_driver_probe(struct pci_dev* pdev,
                                 const struct pci_device_id* ent) {
  int bar, err;
  u16 vendor, device;
  unsigned long mmio_start, mmio_len;
  struct skeleton_driver_priv* drv_priv;

  printk(KERN_INFO "%s: About to attempt config read", __func__);
  pci_read_config_word(pdev, PCI_VENDOR_ID, &vendor);
  pci_read_config_word(pdev, PCI_DEVICE_ID, &device);
  printk(KERN_INFO "%s: 0x%X, 0x%X\n", __func__, vendor, device);

  err = pci_enable_device(pdev);

  if (err) {
    printk(KERN_ERR "%s: Unable to enable PCI device", __func__);
    return err;
  }

  bar = pci_select_bars(pdev,IORESOURCE_MEM);
  printk(KERN_INFO "%s: bar - %d", __func__, bar);

  err = pci_enable_device_mem(pdev);
  if (err) {
    printk(KERN_ERR "%s: Unable to enable device memory", __func__);
    return err;
  }
  
  err = pci_request_region(pdev, bar, MODULE_NAME);

  if (err) {
    printk(KERN_ERR "%s: Unable to request bar region", __func__);
    pci_disable_device(pdev);
    return err;
  }
  
  mmio_start = pci_resource_start(pdev, bar);
  mmio_len = pci_resource_len(pdev, bar);

  printk(KERN_INFO "%s: mmio_start: 0x%X, mmio_len: 0x%X\n", __func__, mmio_start, mmio_len);

  drv_priv = kzalloc(sizeof(struct skeleton_driver_priv), GFP_KERNEL);

  if (!drv_priv) {
    printk(KERN_ERR "%s: Unable to allocate private data for pci device", __func__);
    pci_release_region(pdev, bar);
    pci_disable_device(pdev);
    return -ENOMEM;
  }

  drv_priv->hwmem = ioremap(mmio_start, mmio_len);

  if (!drv_priv->hwmem) {
    printk(KERN_ERR "%s: Unable to reassign hardware pointer", __func__);
    pci_release_region(pdev, bar);
    pci_disable_device(pdev);
    return -EIO;
  }

  pci_set_drvdata(pdev, drv_priv);

  return 0;
}

static void skeleton_driver_remove(struct pci_dev* pdev) {
  pci_disable_device(pdev);
}

static struct pci_driver skeleton_driver = {
    .name = MODULE_NAME,
    .id_table = skeleton_driver_id_table,
    .probe = skeleton_driver_probe,
    .remove = skeleton_driver_remove};

static int skeleton_driver_open(struct inode* inode, struct file* file) {
  struct device_data* data;
  data = container_of(inode->i_cdev, struct device_data, cdev);

  file->private_data = data;

  if (device_open) {
    return -EBUSY;
  }
  device_open++;

  printk(KERN_INFO "%s", __func__);
  return 0;
}

static int skeleton_driver_release(struct inode* inode, struct file* file) {
  // struct device_data* data = DEVICE_DATA(file);

  device_open--;
  printk(KERN_INFO "%s", __func__);
  return 0;
}

static ssize_t skeleton_driver_read(struct file* file,
                                    char __user* user_buffer,
                                    size_t size,
                                    loff_t* offset) {
  struct device_data* data = DEVICE_DATA(file);
  size_t to_read;

  to_read = (size > data->size - *offset) ? (data->size - *offset) : size;
  if (copy_to_user(user_buffer, data->buffer + *offset, to_read) != 0)
    return -EFAULT;
  *offset += to_read;
  printk(KERN_INFO "%s", __func__);
  return to_read;
}

static ssize_t skeleton_driver_write(struct file* file,
                                     const char __user* user_buffer,
                                     size_t size,
                                     loff_t* offset) {
  printk(KERN_INFO "%s called", __func__);
  return 0;
}

static long skeleton_driver_ioctl(struct file* file,
                                  unsigned int cmd,
                                  unsigned long arg) {
  printk(KERN_INFO "%s called", __func__);
  return 0;
}

static struct file_operations skeleton_driver_fops = {
    .owner = THIS_MODULE,
    .open = skeleton_driver_open,
    .release = skeleton_driver_release,
    .read = skeleton_driver_read,
    .write = skeleton_driver_write,
    .unlocked_ioctl = skeleton_driver_ioctl,
};

static int __init skeleton_driver_init(void) {
  printk(KERN_INFO "%s: Hello", __func__);

  if (sizeof(MESSAGE) > sizeof(chr_dev.buffer)) {
    printk(KERN_ERR "Message is too big to fit in buffer");
    return -1;
  }

  memcpy(chr_dev.buffer, MESSAGE, sizeof(MESSAGE));
  chr_dev.size = sizeof(MESSAGE);

  if ((alloc_chrdev_region(&dev, 0, 1, MODULE_NAME)) < 0) {
    printk(KERN_ERR "%s: Major and minor number could not be allocated",
           __func__);
    return -1;
  }

  if ((chrdev_class = class_create(THIS_MODULE, "chr_class")) == NULL) {
    printk(KERN_ERR "Cannot create the struct class for device\n");
    unregister_chrdev_region(dev, 1);
    return -1;
  }

  if ((device_create(chrdev_class, NULL, dev, NULL, MODULE_NAME)) == NULL) {
    printk(KERN_ERR "Cannot create the character device\n");
    class_destroy(chrdev_class);
    unregister_chrdev_region(dev, 1);
    return -1;
  }

  cdev_init(&chr_dev.cdev, &skeleton_driver_fops);
  cdev_add(&chr_dev.cdev, dev, 1);

  printk(KERN_INFO "%s: Kernel module inserted\n", __func__);

  return pci_register_driver(&skeleton_driver);
}

static void __exit skeleton_driver_exit(void) {
  printk(KERN_INFO "%s: Goodbye\n", __func__);

  device_destroy(chrdev_class, dev);

  class_unregister(chrdev_class);
  class_destroy(chrdev_class);

  unregister_chrdev_region(dev, 1);

  pci_unregister_driver(&skeleton_driver);
}

module_init(skeleton_driver_init);
module_exit(skeleton_driver_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Rachel Schroder <rschroder@google.com>");
MODULE_DESCRIPTION("Skeleton PCI driver");
MODULE_VERSION("0.1");