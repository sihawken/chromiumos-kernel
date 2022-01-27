
// TODO: Add license
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kdev_t.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/uaccess.h>

#define MODULE_NAME "sb600spi"
#define MESSAGE "hello\n"
#define DEVICE_DATA(file) ((struct device_data*)file->private_data)
#define MAJOR_NUMBER 0
#define MINOR_NUMBER 0

struct device_data {
  struct cdev cdev;
  char buffer[20];
  size_t size;
};

struct sb600spi_priv {
  u32 spibar;
  int device_open;
  struct device_data chr_dev;
  struct class* chrdev_class;
  dev_t dev;
};

static struct sb600spi_priv* drv_priv = NULL;

static struct pci_device_id sb600spi_id_table[] = {{PCI_DEVICE(0x1022, 0x790e)},
                                                   {
                                                       0,
                                                   }};

MODULE_DEVICE_TABLE(pci, sb600spi_id_table);

static int sb600spi_probe(struct pci_dev* pdev,
                          const struct pci_device_id* id) {
  int ret, bar;
  u16 vendor, device;
  u32 raw_base_addr;
  u32 tmp_dword;
  u8 tmp_byte;

  ret = 0;

  printk(KERN_INFO "%s: About to attempt config read", __func__);
  pci_read_config_word(pdev, PCI_VENDOR_ID, &vendor);
  pci_read_config_word(pdev, PCI_DEVICE_ID, &device);
  printk(KERN_INFO "%s: 0x%X, 0x%X\n", __func__, vendor, device);

  ret = pci_enable_device(pdev);
  if (ret) {
    printk(KERN_ERR "%s: Unable to enable PCI device (error code: %d)",
           __func__, ret);
    return ret;
  }

  bar = 0;
  ret = pci_request_region(pdev, bar, MODULE_NAME);
  if (ret) {
    printk(KERN_ERR "%s: Unable to request bar region (error code: %d)",
           __func__, ret);
    goto _cleanup_pdev;
  }

  // get SPI controller base address
  pci_read_config_dword(pdev, 0xa0, &raw_base_addr);
  drv_priv->spibar = raw_base_addr & 0xffffffe0;  // remove bits 4-0 (reserved)
  printk(KERN_INFO "%s spibar: 0x%x", __func__, drv_priv->spibar);

  // If the BAR has address 0, it is unlikely SPI is used
  if (!drv_priv->spibar) {
    ret = -1;
    goto _cleanup_pdev;
  }
  printk("%s: RBA: 0x%X", __func__, raw_base_addr);

  tmp_dword = (raw_base_addr >> 1);
  tmp_dword &= 0x1;
  printk(KERN_INFO "%s: SpiRomEnable=%i", __func__, tmp_dword);

  pci_read_config_byte(pdev, 0xba, &tmp_byte);
  // tmp_byte = (tmp_byte & 0x4) >> 2;
  // tmp_byte = 237;
  printk(KERN_INFO "%s: PrefetchEnSPIFromIMC=%i or 0x%X", __func__, tmp_byte, tmp_byte);
  tmp_byte &= 0x4;
  printk(KERN_INFO "%s: PrefetchEnSPIFromIMC=%i", __func__, tmp_byte);
  tmp_byte = tmp_byte >> 2;
  // printk(KERN_INFO "%s: PrefetchEnSPIFromIMC=%i", __func__, tmp_byte); //problem line

  

  pci_set_drvdata(pdev, drv_priv);
  return 0;
  // if (ret) {
  // _cleanup_region:
  //   pci_release_region(pdev, bar);
  _cleanup_pdev:
    pci_disable_device(pdev);
  // }
  return ret;
}

static void sb600spi_remove(struct pci_dev* pdev) {
  pci_disable_device(pdev);
}

static struct pci_driver sb600spi = {.name = MODULE_NAME,
                                     .id_table = sb600spi_id_table,
                                     .probe = sb600spi_probe,
                                     .remove = sb600spi_remove};

static int sb600spi_open(struct inode* inode, struct file* file) {
  struct device_data* data;
  data = container_of(inode->i_cdev, struct device_data, cdev);

  file->private_data = data;

  if (drv_priv->device_open) {
    printk(KERN_ERR "%s: Device is busy, cannot open", __func__);
    return -EBUSY;
  }
  drv_priv->device_open++;

  printk(KERN_INFO "%s", __func__);
  return 0;
}

static int sb600spi_release(struct inode* inode, struct file* file) {
  drv_priv->device_open--;
  printk(KERN_INFO "%s", __func__);
  return 0;
}

static ssize_t sb600spi_read(struct file* file,
                             char __user* user_buffer,
                             size_t size,
                             loff_t* offset) {
  struct device_data* data = DEVICE_DATA(file);
  size_t to_read;
  if (data->size - *offset <= 0) {
    printk(KERN_ERR "%s: Offset beyond EOF");
    return -1;
  }
  to_read = (size > data->size - *offset) ? (data->size - *offset) : size;
  if (copy_to_user(user_buffer, data->buffer + *offset, to_read) != 0)
    return -EFAULT;
  *offset += to_read;
  printk(KERN_INFO "%s", __func__);
  return to_read;
}

static ssize_t sb600spi_write(struct file* file,
                              const char __user* user_buffer,
                              size_t size,
                              loff_t* offset) {
  printk(KERN_INFO "%s called", __func__);
  return 0;
}

static long sb600spi_ioctl(struct file* file,
                           unsigned int cmd,
                           unsigned long arg) {
  printk(KERN_INFO "%s called. cmd: %u  arg %lu", __func__, cmd, arg);
  return 0;
}

static struct file_operations sb600spi_fops = {
    .owner = THIS_MODULE,
    .open = sb600spi_open,
    .release = sb600spi_release,
    .read = sb600spi_read,
    .write = sb600spi_write,
    .unlocked_ioctl = sb600spi_ioctl,
};

static int __init sb600spi_init(void) {
  drv_priv = kzalloc(sizeof(struct sb600spi_priv), GFP_KERNEL);
  if (!drv_priv) {
    printk(KERN_ERR "%s: Unable to allocate private data for pci device",
           __func__);
    return -ENOMEM;
  }
  drv_priv->device_open = 0;
  drv_priv->chrdev_class = NULL;

  if (sizeof(MESSAGE) > sizeof(drv_priv->chr_dev.buffer)) {
    printk(KERN_ERR "Message is too big to fit in buffer");
    goto _cleanup_drv_priv;
  }

  memcpy(drv_priv->chr_dev.buffer, MESSAGE, sizeof(MESSAGE));
  drv_priv->chr_dev.size = sizeof(MESSAGE);

  if ((alloc_chrdev_region(&drv_priv->dev, 0, 1, MODULE_NAME)) < 0) {
    printk(KERN_ERR "%s: Major and minor number could not be allocated",
           __func__);
    goto _cleanup_drv_priv;
  }

  if ((drv_priv->chrdev_class = class_create(THIS_MODULE, "chr_class")) ==
      NULL) {
    printk(KERN_ERR "Cannot create the struct class for device\n");
    goto _cleanup_chrdev_region;
  }

  if ((device_create(drv_priv->chrdev_class, NULL, drv_priv->dev, NULL,
                     MODULE_NAME)) == NULL) {
    printk(KERN_ERR "Cannot create the character device\n");
    goto _cleanup_chrdev_class;
  }

  cdev_init(&drv_priv->chr_dev.cdev, &sb600spi_fops);
  cdev_add(&drv_priv->chr_dev.cdev, drv_priv->dev, 1);

  printk(KERN_INFO "%s: Kernel module inserted\n", __func__);

  return pci_register_driver(&sb600spi);

_cleanup_chrdev_class:
  class_destroy(drv_priv->chrdev_class);
_cleanup_chrdev_region:
  unregister_chrdev_region(drv_priv->dev, 1);
_cleanup_drv_priv:
  kfree(drv_priv);
  drv_priv = NULL;
  return -1;
}

static void __exit sb600spi_exit(void) {
  printk(KERN_INFO "%s: Goodbye\n", __func__);

  device_destroy(drv_priv->chrdev_class, drv_priv->dev);

  class_unregister(drv_priv->chrdev_class);
  class_destroy(drv_priv->chrdev_class);

  unregister_chrdev_region(drv_priv->dev, 1);

  kfree(drv_priv);
  drv_priv = NULL;

  pci_unregister_driver(&sb600spi);
}

module_init(sb600spi_init);
module_exit(sb600spi_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Rachel Schroder <rschroder@google.com>");
MODULE_DESCRIPTION("sb600spi driver");
MODULE_VERSION("0.1");