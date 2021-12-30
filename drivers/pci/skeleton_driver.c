/* pci device present in betty vm:
USB controller [0c03]: Intel Corporation 82371SB PIIX3 USB [Natoma/Triton II] [8086:7020]
*/

#include <linux/init.h>
#include <linux/module.h>
#include <linux/pci.h>

#define DRIVER_NAME "skeleton_pci_driver"

static struct pci_device_id skeleton_driver_id_table[] = {
        { PCI_DEVICE(0x8086, 0x7020)},
        {0,}
};

MODULE_DEVICE_TABLE(pci, skeleton_driver_id_table);

static int skeleton_driver_probe(struct pci_dev *pdev, const struct pci_device_id *ent) {
        int err;

        printk(KERN_INFO "Skeleton driver: driver_probe");

        err = pci_enable_device(pdev);

        if (err) {
                return err;
        }
        return 0;
}

static void skeleton_driver_remove(struct pci_dev *pdev) {
        pci_disable_device(pdev);
}

static struct pci_driver skeleton_driver = {
        .name = DRIVER_NAME,
        .id_table = skeleton_driver_id_table,
        .probe = skeleton_driver_probe,
        .remove = skeleton_driver_remove
};

static int __init skeleton_driver_init(void) {
        printk(KERN_INFO "Skeleton driver: driver_init");
        return pci_register_driver(&skeleton_driver);
}

static void __exit skeleton_driver_exit(void) {
        printk(KERN_INFO "Skeleton driver: driver_exit");
        pci_unregister_driver(&skeleton_driver);
}

module_init(skeleton_driver_init);
module_exit(skeleton_driver_exit);