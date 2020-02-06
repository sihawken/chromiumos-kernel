#include <linux/delay.h>
#include <linux/dma-buf.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/pci_ids.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_pci.h>
#include <linux/virtio_ring.h>
#include <linux/power_supply.h>

#define D(fmt, args...) pr_debug("%s: %d: " fmt, __func__, __LINE__, ##args)

struct virtio_ps {
    struct power_supply *psy;
};

struct virtps_drv_data {
    int test;
};

static enum power_supply_property virtio_ps_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CHARGE_COUNTER,
    POWER_SUPPLY_PROP_CHARGE_NOW,
    POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_MANUFACTURER,
};

static char *supplied_to[] = {"TODO"};

static int virtps_get_prop(struct power_supply *psy,
                           enum power_supply_property psp,
                           union power_supply_propval *val) {
    switch (psp) {
    /* case POWER_SUPPLY_PROP_STATUS: */
    /*     val->intval = 1; */
    /*     break; */
    /* case POWER_SUPPLY_PROP_ONLINE: */
    /*     val->intval = 1; */
    /*     break; */
    /* case POWER_SUPPLY_PROP_CURRENT_MAX: */
    /*     val->intval = 3000 * 1000; */
    /*     break; */
    case POWER_SUPPLY_PROP_MODEL_NAME:
        val->strval = "virtual power supply";
        break;
    case POWER_SUPPLY_PROP_MANUFACTURER:
        val->strval = "chrome os omgz";
        break;
    /* // See https://cs.corp.google.com/pi-arc-dev/system/core/healthd/BatteryMonitor.cpp?rcl=0056e7578d28e21d1bd2350e819bbaa3fb5e5da6&l=595 */
    /* case POWER_SUPPLY_PROP_CHARGE_COUNTER: */
    /* case POWER_SUPPLY_PROP_CHARGE_NOW: */
    /*     val->intval = 2500 * 1000; */
    /*     break; */
    /* case POWER_SUPPLY_PROP_CHARGE_FULL: */
    /*     val->intval = 5000 * 1000; */
    /*     break; */
    default:
        return -EINVAL;
    }

    return 0;
}

static int virtps_set_prop(struct power_supply *psy,
                           enum power_supply_property psp,
                           const union power_supply_propval *val) {
    return -EINVAL;
}

static int virtps_prop_is_writeable(struct power_supply *psy, enum power_supply_property psp) {
    // Nothing is writeable.
    return 0;
}

static void virtps_external_power_changed(struct power_supply *psy) {
    struct device *dev = &psy->dev;
    dev_dbg(dev, "virtps_external_power_changed");
}

static struct power_supply_desc virtps_desc = {
    .name = "virtps_desc name",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = virtio_ps_props,
	.num_properties = ARRAY_SIZE(virtio_ps_props),
	.get_property = virtps_get_prop,
    .set_property = virtps_set_prop,
    .property_is_writeable = virtps_prop_is_writeable,
	.external_power_changed = virtps_external_power_changed
};

static int virtps_probe(struct virtio_device *virt_dev) {
    struct device *dev = &virt_dev->dev;
    struct virtio_ps *ps_dev;
    D("virtps_probe start");

    ps_dev = devm_kzalloc(dev, sizeof(struct virtio_ps), GFP_KERNEL);
    if (!ps_dev)
        return -ENOMEM;
    virt_dev->priv = ps_dev;

    {
        struct power_supply_config psy_cfg = {};
        struct virtps_drv_data *drv_data = devm_kzalloc(dev, sizeof(struct virtps_drv_data), GFP_KERNEL);
        if (!drv_data)
            return -ENOMEM;

        psy_cfg.drv_data = drv_data;
        psy_cfg.supplied_to = supplied_to;
        psy_cfg.num_supplicants = ARRAY_SIZE(supplied_to);

        {
            struct power_supply *psy = power_supply_register_no_ws(dev, &virtps_desc, &psy_cfg);
            if (!psy)
                return -EINVAL;
            ps_dev->psy = psy;
        }
    }

    D("virtps_probe end");
    return 0;
}

static void virtps_remove(struct virtio_device *virt_dev) {

}

static struct virtio_device_id id_table[] = {
                                             { VIRTIO_ID_PS, VIRTIO_DEV_ANY_ID },
                                             { 0 }
};

static struct virtio_driver virtio_ps_driver = {
                                                .driver.name = KBUILD_MODNAME,
                                                .driver.owner = THIS_MODULE,
                                                .id_table = id_table,
                                                .probe = virtps_probe,
                                                .remove = virtps_remove,
};

module_virtio_driver(virtio_ps_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio power_supply driver");
MODULE_AUTHOR("Google");
MODULE_LICENSE("GPL v2");
