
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
#define MAX_READ_WRITE_CNT 8
#define FIFO_SIZE 71
#define TX_BYTE_COUNT 0x48
#define RX_BYTE_COUNT 0x4b
#define SPI_CNTRL0 0
#define SPIBAR_MASK 0xffffffe0
#define SPIBAR_VIRT_OFFSET 0xfff
#define EXECUTE_OPCODE BIT(0)
#define ALT_SPI_CS 0x1D
#define GPIO1x 0xAB
#define GPIO3x 0x83
#define GPIO4x 0xA7
#define FIFO 0x80
#define SPI_READ 0x03
#define ROM_PROTECT 0x50
#define SPI_BASE_ADDR 0xa0
#define ROM_DMA_CTL_HOST_CTL 0xb8

#undef pr_fmt
#define pr_fmt(fmt) "%s:%s: " fmt, KBUILD_MODNAME, __func__

struct device_data {
  struct cdev cdev;
  char buffer[MAX_READ_WRITE_CNT];
  size_t size;
};

struct sb600spi_priv {
  u8 __iomem* spibar;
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

static void clear_rom_prot(struct pci_dev* dev) {
  u8 reg;
  u32 prot;

  for (reg = ROM_PROTECT; reg < ROM_PROTECT + 0x10; reg += 4) {
    prot = pci_read_config_dword(dev, reg, &prot);
    // No protection flags for this region?
    if ((prot & 0x3) == 0) {
      pr_info("No protection for reg 0x%X.\n", reg);
      continue;
    }
    pr_info("Chipset %s%sprotected flash from 0x%08X to 0x%08X, unlocking...",
            (prot & 0x2) ? "read " : "", (prot & 0x1) ? "write " : "",
            (prot & 0xfffff800),
            (prot & 0xfffff800) + (((prot & 0x7fc) << 8) | 0x3ff));
    prot &= 0xfffffffc;
    pci_write_config_byte(dev, reg, prot);
    pci_read_config_dword(dev, reg, &prot);
    if ((prot & 0x3) != 0) {
      pr_err(
          "Disabling %s%sprotection of flash addresses from 0x%08X to 0x%08X "
          "failed.\n",
          (prot & 0x2) ? "read " : "", (prot & 0x1) ? "write " : "",
          (prot & 0xfffff800),
          (prot & 0xfffff800) + (((prot & 0x7fc) << 8) | 0x3ff));
      continue;
    }
    pr_info("done.\n");
  }
}

static int sb600spi_probe(struct pci_dev* pdev,
                          const struct pci_device_id* id) {
  int ret, bar;
  u16 vendor, device;
  u32 raw_base_addr;
  u8 tmp_byte;
  u32 tmp_dword;
  struct pci_dev* smbus_dev = NULL;
  u8 reg;

  ret = 0;
  pci_read_config_word(pdev, PCI_VENDOR_ID, &vendor);
  pci_read_config_word(pdev, PCI_DEVICE_ID, &device);
  pr_info("0x%X, 0x%X\n", vendor, device);

  clear_rom_prot(pdev);

  ret = pci_enable_device(pdev);
  if (ret) {
    pr_err("Unable to enable PCI device (error code: %d)\n", ret);
    return ret;
  }

  bar = 0;
  ret = pci_request_region(pdev, bar, MODULE_NAME);
  if (ret) {
    pr_err("Unable to request bar region (error code: %d)\n", ret);
    goto _cleanup_pdev;
  }

  // get SPI controller base address
  pci_read_config_dword(pdev, SPI_BASE_ADDR, &raw_base_addr);
  tmp_dword = raw_base_addr & SPIBAR_MASK;  // remove bits 4-0 (reserved)
  pr_info("SPI base address is at 0x%X\n", tmp_dword);

  // If the BAR has address 0, it is unlikely SPI is used
  if (!tmp_dword) {
    ret = -1;
    goto _cleanup_pdev;
  }

  // Remap I/O memory with 4k boundaries
  drv_priv->spibar = ioremap(tmp_dword & 0xfffff000, 0x1000);
  if (!drv_priv->spibar) {
    pr_err("Unable to remap I/O memory\n");
    ret = -1;
    goto _cleanup_pdev;
  }

  drv_priv->spibar += tmp_dword & SPIBAR_VIRT_OFFSET;

  pr_info("SpiRomEnable=%u, ", (raw_base_addr >> 1) & 0x1);
  printk(KERN_CONT "RouteTpm2Sp=%u, ", (raw_base_addr >> 3) & 0x1);

  pci_read_config_byte(pdev, 0xba, &tmp_byte);
  printk(KERN_CONT "PrefetchEnSPIFromIMC=%u, ", (tmp_byte & 0x4) >> 2);

  pci_read_config_byte(pdev, ROM_DMA_CTL_HOST_CTL + 0x3, &tmp_byte);
  printk(KERN_CONT "PrefetchEnSPIFromHost=%u\n", tmp_byte & 0x1);

  if (ret) {
    pr_err("Could not read SPICntrol0\n");
    goto _cleanup_iomap;
  }

  tmp_dword = ioread32(drv_priv->spibar + SPI_CNTRL0);
  pr_info("(0x%X) SpiArbEnable=%u, ", tmp_dword, (tmp_dword >> 19) & 0x1);
  printk(KERN_CONT "IllegalAccess=%u, ", (tmp_dword >> 21) & 0x01);
  printk(KERN_CONT "SpiAccessMacRomEn=%u, ", (tmp_dword >> 22) & 0x1);
  printk(KERN_CONT "SpiHostAccessRomEn=%u, ", (tmp_dword >> 23) & 0x1);
  printk(KERN_CONT "ArbWaitCount=%u, ", (tmp_dword >> 24) & 0x7);
  printk(KERN_CONT "SpiBusy=%u\n", (tmp_dword >> 31) & 0x1);

  if (((tmp_dword >> 22) & 0x1) == 0 || ((tmp_dword >> 23) & 0x1) == 0) {
    pr_err(
        "State of SpiAccessMacRomEn or SpiHostAccessRomEn prohibits full "
        "access.\n");
  }

  tmp_byte = ioread8(drv_priv->spibar + ALT_SPI_CS);
  pr_info("Using SPI_CS%d\n", tmp_byte & 0x3);

  /* Look for the smbus device */
  smbus_dev = pci_get_device(0x1002, 0x4385, smbus_dev);
  if (!smbus_dev) {
    smbus_dev = pci_get_device(0x1022, 0x780b, smbus_dev);  // AMD FCH
  }
  if (!smbus_dev) {
    smbus_dev = pci_get_device(0x1022, 0x790b, smbus_dev);  // AMD FP4
  }
  if (!smbus_dev) {
    pr_err("SMBus device not found, Not enabling SPI.\n");
    ret = -1;
    goto _cleanup_iomap;
  }

  // Note about the bit tests below: If a bit is zero, the GPIO is SPI.
  // GPIO11/SPI_DO and GPIO12/SPI_DI status
  pci_read_config_byte(smbus_dev, GPIO1x, &reg);
  reg &= BIT(7) | BIT(6); /* select relevant gpio pins.*/;
  pr_info("GPIO11 is used for %s, ", (reg & BIT(6)) ? "GPIO" : "SPI_DO");
  printk(KERN_CONT "GPIO12 is used for %s, ", (reg & BIT(7)) ? "GPIO" : "SPI_DI");
  if (reg != 0x00) {
    pr_info("Not enabling SPI\n");
    return 0;
  }

  // GPIO31/SPI_HOLD and GPIO32/SPI_CS status
  pci_read_config_byte(smbus_dev, GPIO3x, &reg);
  reg &= BIT(7) | BIT(6); /* select relevant gpio pins.*/;
  printk(KERN_CONT "GPIO31 is used for %s, ", (reg & BIT(6)) ? "GPIO" : "SPI_HOLD");
  printk(KERN_CONT "GPIO32 is used for %s, ", (reg & BIT(7)) ? "GPIO" : "SPI_CS");
  // SPI_HOLD is not used on all boards, filter it out.
  if ((reg & BIT(8)) != 0x00) {
    pr_info("Not enabling SPI\n");
    return 0;
  }

  // GPIO47/SPI_CLK status
  pci_read_config_byte(smbus_dev, GPIO4x, &reg);
  reg &= BIT(7);
  printk(KERN_CONT "GPIO47 is used for %s\n", (reg & BIT(7)) ? "GPIO" : "SPI_CLK");
  if (reg != 0x00) {
    pr_info("Not enabling SPI\n");
    return 0;
  }

  pci_dev_put(smbus_dev);

  pci_set_drvdata(pdev, drv_priv);

  if (ret == 0) {
    goto _exit;
  }

_cleanup_iomap:
  iounmap(drv_priv->spibar);
_cleanup_pdev:
  pci_disable_device(pdev);
_exit:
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
    pr_err("Device is busy, cannot open\n");
    return -EBUSY;
  }
  drv_priv->device_open++;

  printk(KERN_INFO "%s\n", __func__);
  return 0;
}

static int sb600spi_release(struct inode* inode, struct file* file) {
  drv_priv->device_open--;
  printk(KERN_INFO "%s\n", __func__);
  return 0;
}

static ssize_t sb600spi_read(struct file* file,
                             char __user* user_buffer,
                             size_t size,
                             loff_t* offset) {
  size_t ret = 0;
  // struct device_data* data = NULL;
  unsigned char readarr[MAX_READ_WRITE_CNT];
  int writecnt = 0;
  int readcnt;
  u8 tmp;
  unsigned int count;

  if (size == 0) {
    goto _exit;
  }
  
  readcnt = size > (MAX_READ_WRITE_CNT - *offset) ? (MAX_READ_WRITE_CNT - *offset) : size;
  if (readcnt > MAX_READ_WRITE_CNT) {
    pr_err("SPI controller can not receive %d bytes, it is limited to %d bytes\n",
           readcnt, MAX_READ_WRITE_CNT);
    ret = -1;
    goto _exit;
  }
  iowrite8(SPI_READ, drv_priv->spibar);

  // Use the extended TxByteCount and RxByteCount register.
  iowrite8(writecnt, drv_priv->spibar + TX_BYTE_COUNT);
  iowrite8(readcnt, drv_priv->spibar + RX_BYTE_COUNT);

  // //Execute command
  pr_info("Executing command...");

  tmp = ioread8(drv_priv->spibar + SPI_CNTRL0 + 2);
  tmp |= EXECUTE_OPCODE;
  iowrite8(tmp, drv_priv->spibar + SPI_CNTRL0 + 2);
  while (ioread8(drv_priv->spibar + SPI_CNTRL0 + 2) & 1) {
    ;
  }
  printk(KERN_CONT " Done\n");

  pr_info("Reading buffer: ");
  for (count = 0; count < readcnt; count++) {
    readarr[count] = ioread8(drv_priv->spibar + FIFO + count % FIFO_SIZE);
    printk(KERN_CONT "[%02X]", readarr[count]);
  }
  printk(KERN_CONT "\n");

  // memcpy(drv_priv->chr_dev.buffer, readarr, readcnt);
  // drv_priv->chr_dev.size = readcnt;

  // data = DEVICE_DATA(file);

  pr_info("Read count: %d\n", readcnt);
  if (copy_to_user(user_buffer, readarr, readcnt) != 0) {
    pr_info("Copy to user failed.\n");
    ret = -EFAULT;
    goto _exit;
  }
  pr_info("offset: %d\n",*offset);
  pr_info("ret: %d", ret);
  *offset += readcnt;
  ret = readcnt;
_exit:
  return ret;
}

static ssize_t sb600spi_write(struct file* file,
                              const char __user* user_buffer,
                              size_t size,
                              loff_t* offset) {
  printk(KERN_INFO "%s\n", __func__);
  return 0;
}

static long sb600spi_ioctl(struct file* file,
                           unsigned int cmd,
                           unsigned long arg) {
  pr_info("called. cmd: %u  arg %lu\n", __func__, cmd, arg);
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
    pr_info("Unable to allocate private data for pci device\n");
    return -ENOMEM;
  }
  drv_priv->device_open = 0;
  drv_priv->chrdev_class = NULL;

  if (sizeof(MESSAGE) > sizeof(drv_priv->chr_dev.buffer)) {
    pr_err("Message is too big to fit in buffer\n");
    goto _cleanup_drv_priv;
  }

  memcpy(drv_priv->chr_dev.buffer, MESSAGE, sizeof(MESSAGE));
  drv_priv->chr_dev.size = sizeof(MESSAGE);

  if ((alloc_chrdev_region(&drv_priv->dev, 0, 1, MODULE_NAME)) < 0) {
    pr_err("Major and major number could not be allocated\n");
    goto _cleanup_drv_priv;
  }

  if ((drv_priv->chrdev_class = class_create(THIS_MODULE, "chr_class")) ==
      NULL) {
    pr_err("Cannot create the struct class for device\n");
    goto _cleanup_chrdev_region;
  }

  if ((device_create(drv_priv->chrdev_class, NULL, drv_priv->dev, NULL,
                     MODULE_NAME)) == NULL) {
    pr_err("Cannot create the character device\n");
    goto _cleanup_chrdev_class;
  }

  cdev_init(&drv_priv->chr_dev.cdev, &sb600spi_fops);
  cdev_add(&drv_priv->chr_dev.cdev, drv_priv->dev, 1);

  pr_info("%s module inserted\n", MODULE_NAME);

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
  pr_info("Goodbye\n");
  iounmap(drv_priv->spibar);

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