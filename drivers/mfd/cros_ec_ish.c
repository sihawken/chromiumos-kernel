/*
 * PCI device driver for ISH
 *
 * Copyright (c) 2014-2015, Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#define DEBUG
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/errno.h>
#include <linux/pci.h>
#include <linux/jiffies.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>

#include "ish-regs.h"

#define CROS_SH_DEV_NAME "cros_sh"
#define SKL_DEVICE_ID		0x9D35
#define	IPC_PAYLOAD_SIZE	128
#define to_ish_hw(dev) (struct ish_hw *)((dev)->hw)


struct ish_hw {
	void __iomem *mem_addr;
};


/*
 *  ish pci driver strings
 */
static bool nomsi;
module_param_named(nomsi, nomsi, bool, S_IRUGO | S_IWUSR);
MODULE_PARM_DESC(nomsi, "don't use msi (default = false)");


/**
 * struct ish_device -  ISH device struct
 *
 */
struct ish_device {
	struct pci_dev *pdev;	/* pointer to pci device struct */
	struct cros_ec_device *ec_dev;
	u8 *obuff, *ibuff;
	size_t	mtu;
	char hw[0] __aligned(sizeof(void *));
};


/**
 * ish_reg_read - reads 32bit register
 *
 * @dev: the device structure
 * @offset: offset from which to read the data
 */
static inline u32 ish_reg_read(const struct ish_device *dev,
	unsigned long offset)
{
	struct ish_hw *hw = to_ish_hw(dev);

	return readl(hw->mem_addr + offset);
}

/**
 * ish_reg_write - Writes 32bit register
 *
 * @dev: the device structure
 * @offset: offset from which to write the data
 * @value: the byte to write
 */
static inline void ish_reg_write(struct ish_device *dev, unsigned long offset,
	u32 value)
{
	struct ish_hw *hw = to_ish_hw(dev);

	writel(value, hw->mem_addr + offset);
}

/**
 * ish_intr_enable - enables ish device interrupts
 *
 * @dev: the device structure
 */
static void ish_intr_enable(struct ish_device *dev)
{
	uint32_t		host_pimr_val;

	host_pimr_val = ish_reg_read(dev, IPC_REG_PIMR);
	host_pimr_val |= IPC_PIMR_INT_EN_BIT;
	host_pimr_val &= ~IPC_HOST2ISH_BUSYCLEAR_MASK_BIT;
	ish_reg_write(dev, IPC_REG_PIMR, host_pimr_val);
}

/**
 * ish_intr_disable - disables ish device interrupts
 *
 * @dev: the device structure
 */
static void ish_intr_disable(struct ish_device *dev)
{
	uint32_t        host_pimr_val;

	host_pimr_val = ish_reg_read(dev, IPC_REG_PIMR);
	host_pimr_val &= ~IPC_PIMR_INT_EN_BIT;
	host_pimr_val &= ~IPC_HOST2ISH_BUSYCLEAR_MASK_BIT;
	ish_reg_write(dev, IPC_REG_PIMR, host_pimr_val);
}



/**
 * ish_set_host_rdy - sets host comm reg
 *
 * @dev: the device structure
 */
static void ish_set_host_rdy(struct ish_device *dev)
{
	u32  host_status = ish_reg_read(dev, IPC_REG_HOST_COMM);

	IPC_SET_HOST_READY(host_status);
	ish_reg_write(dev, IPC_REG_HOST_COMM, host_status);
	host_status = ish_reg_read(dev, IPC_REG_HOST_COMM);
}


/**
 * ish_clr_host_rdy - clears host comm reg
 *
 * @dev: the device structure
 */
static void ish_clr_host_rdy(struct ish_device *dev)
{
	u32  host_status = ish_reg_read(dev, IPC_REG_HOST_COMM);

	IPC_CLEAR_HOST_READY(host_status);
	ish_reg_write(dev, IPC_REG_HOST_COMM, host_status);
	host_status = ish_reg_read(dev, IPC_REG_HOST_COMM);
}

/**
 * ish_hw_start - ish device init
 *
 * @dev: the device structure
 */
static int ish_hw_start(struct ish_device *dev)
{
	struct ish_hw *hw = to_ish_hw(dev);

	ish_set_host_rdy(dev);

	writel(IPC_RMP2_DMA_ENABLED, hw->mem_addr + IPC_REG_ISH_RMP2);
	writel(IPC_DRBL_BUSY_BIT, hw->mem_addr + IPC_REG_HOST2ISH_DRBL);
	ish_intr_enable(dev);
	return 0;
}

/**
 * ish_dev_init - ish device init
 *
 * @pdev: the pci device structure
 *
 * returns ish_device*
 */
static struct ish_device *ish_dev_init(struct pci_dev *pdev)
{

	struct ish_device *dev;

	dev = kzalloc(sizeof(struct ish_device) +	sizeof(struct ish_hw),
			GFP_KERNEL);
	if (!dev)
		return NULL;
	dev->pdev = pdev;
	dev->mtu = IPC_PAYLOAD_SIZE;
	dev->obuff = kzalloc(dev->mtu, GFP_KERNEL);
	if (!dev->obuff)
		goto free_dev;
	dev->ibuff = kzalloc(dev->mtu, GFP_KERNEL);
	if (!dev->ibuff)
		goto free_buff;

	return dev;

free_buff:
	kfree(dev->obuff);
free_dev:
	kfree(dev);

	return NULL;
}

/**
 * check_generated_interrupt - Checks if interrupt is generated
 *
 * @dev: the device structure
 *
 * returns bool
 */
static bool check_generated_interrupt(const struct ish_device *dev)
{
	bool interrupt_generated = true;
	u32 pisr_val = 0;

	pisr_val = ish_reg_read(dev, IPC_REG_PISR);
	interrupt_generated = IPC_INT_FROM_ISH_TO_HOST(pisr_val);
	return interrupt_generated;
}

static int ish_response_timed_out(const struct ish_device *dev)
{
	unsigned long one_second = jiffies + 10 * HZ;

	usleep_range(200, 300);
	do {
		if (check_generated_interrupt(dev)) {
			/* Clear the doorbell */
			ish_reg_write((struct ish_device *)dev,
				IPC_REG_ISH2HOST_DRBL, 0);
			return 0;
		}
		usleep_range(100, 200);
	} while (time_before(jiffies, one_second));

	dev_dbg(&dev->pdev->dev, "ISH: Interrupt NOT generated\n");
	return 1;
}

static int ish_wait_ish_drbl_set(const struct ish_device *dev, int *pkt_len)
{
	unsigned long one_second = jiffies + (HZ);
	uint32_t doorbell_val;

	*pkt_len = 0;
	usleep_range(200, 300);
	do {
		doorbell_val = ish_reg_read(dev, IPC_REG_ISH2HOST_DRBL);
		if ((doorbell_val & IPC_DRBL_BUSY_BIT) == IPC_DRBL_BUSY_BIT) {
			*pkt_len = doorbell_val & 0x3FF;
			return 0;
		}
		usleep_range(100, 200);
	} while (time_before(jiffies, one_second));

	dev_dbg(&dev->pdev->dev, "ISH: Doorbell NOT set!\n");
	return 1;

}

static int ish_wait_host_drbl_clear(const struct ish_device *dev)
{
	unsigned long one_second = jiffies + HZ;
	uint32_t doorbell_val;

	usleep_range(200, 300);
	do {
		doorbell_val = ish_reg_read(dev, IPC_REG_HOST2ISH_DRBL);
		if ((doorbell_val & IPC_DRBL_BUSY_BIT) != IPC_DRBL_BUSY_BIT)
			return 0;

		usleep_range(100, 200);
	} while (time_before(jiffies, one_second));

	dev_dbg(&dev->pdev->dev, "ISH: Doorbell NOT clear!\n");
	return 1;

}

static const char * const sh_dev_name(void)
{
	return CROS_SH_DEV_NAME;
}

static int cros_ec_cmd_xfer_ish(struct cros_ec_device *ec,
				struct cros_ec_command *msg)
{
	int ret = 0;
	struct ish_device *ish_dev;
	int packet_len;
	u8 sum = 0;
	u32 doorbell_val;
	u32 reg_addr;
	int rem, i;
	u32 *r_buf;
	u32 length;
	struct ec_host_request *ec_req;
	struct ec_host_response *ec_rsp;

	/* validate msg size */
	if (msg->outsize > EC_PROTO2_MAX_PARAM_SIZE ||
	    msg->insize > EC_PROTO2_MAX_PARAM_SIZE) {
		dev_err(ec->dev,
			"invalid buffer sizes (out %d, in %d)\n",
			msg->outsize, msg->insize);
		return -EINVAL;
	}

	ish_dev = (struct ish_device *)ec->priv;

	pr_devel("msg->command = 0x%0x\n", msg->command);

	/* V3 protocol... */
	packet_len = msg->outsize + sizeof(struct ec_host_request);
	length = packet_len;

	ec_req = (struct ec_host_request *)ish_dev->obuff;
	ec_req->struct_version = EC_HOST_REQUEST_VERSION;
	ec_req->command = msg->command;
	ec_req->command_version = msg->version;
	ec_req->reserved = 0;
	ec_req->data_len = msg->outsize;
	ec_req->checksum = 0;

	if (msg->outsize > 0)
		memcpy(ish_dev->obuff + sizeof(struct ec_host_request),
			msg->outdata, msg->outsize);

	/* copy message payload and compute checksum */
	for (i = 0; i < packet_len; i++)
		sum += ish_dev->obuff[i];

	ec_req->checksum = 0x100 - (sum & 0xFF);

	ish_wait_host_drbl_clear(ish_dev);

	ish_intr_disable(ish_dev);

	for (i = 0, reg_addr = IPC_REG_HOST2ISH_MSG ; i < packet_len/4;
			i++, reg_addr += 4)
		ish_reg_write(ish_dev, reg_addr, ((u32 *)ish_dev->obuff)[i]);

	pr_devel("\n");

	rem = packet_len & 0x3;
	pr_devel("[ISH] ****** REQUEST msg to ISH: len=0x%0x\n", packet_len);
	for (i = 0; i < (packet_len-rem); i++)
		pr_devel("0x%0X,", ish_dev->obuff[i]);

	if (rem > 0) {
		u32 reg = 0;

		memcpy(&reg, &((u32 *)ish_dev->obuff)[packet_len >> 2], rem);
		ish_reg_write(ish_dev, reg_addr, reg);
		pr_devel("0x%0x,", reg);
	}

	/* re-enable interrupts (?) */
	ish_intr_enable(ish_dev);

	doorbell_val = IPC_BUILD_MSG(0x4, packet_len);
	ish_reg_write(ish_dev, IPC_REG_HOST2ISH_DRBL, doorbell_val);
	pr_devel("Writing complete\n");

	/* wait for response/timeout (1s) */
	if (ish_wait_ish_drbl_set(ish_dev, &packet_len))
		return -EBUSY;

	/* read input data and validate cksum */
	ish_intr_disable(ish_dev);

	pr_devel("---------\n");
	pr_devel("[ISH] : ***** RESPONSE from ISH: len=0x%0x\n", packet_len);
	rem = 0;
	r_buf = (u32 *)ish_dev->ibuff;

	for (i = 0, reg_addr = IPC_REG_ISH2HOST_MSG; i < packet_len/4;
		i++, reg_addr += 4) {
		*r_buf = ish_reg_read(ish_dev, reg_addr);
		r_buf++;
	}

	rem = packet_len & 0x3;
	if (rem > 0) {
		u32 r;

		r = ish_reg_read(ish_dev, reg_addr);
		memcpy(r_buf, &r, rem);
	}

	sum = 0;
	for (i = 0; i < packet_len; i++) {
		sum += ish_dev->ibuff[i];
		pr_devel("0x%X,", ish_dev->ibuff[i]);
	}

	sum &= 0xFF;

	if (sum) {
		dev_err(ec->dev, "bad packet checksum\n");
		ret = -EBADMSG;
	}

	ec_rsp = (struct ec_host_response *)ish_dev->ibuff;
	pr_devel("ec_rsp->result = %d\n", ec_rsp->result);
	if (ec_rsp->result != EC_RES_SUCCESS) {
		dev_err(ec->dev, "Result = %d\n", ec_rsp->result);
		ret = -1;
	}

	msg->insize = packet_len - sizeof(struct ec_host_response);
	if (msg->insize >= 0)
		memcpy(msg->indata,
			ish_dev->ibuff + sizeof(struct ec_host_response),
			packet_len);

	/* Clear the doorbell */
	ish_reg_write(ish_dev, IPC_REG_ISH2HOST_DRBL, 0);
	ish_intr_enable(ish_dev);

	return ret;
}

static DEFINE_MUTEX(ish_mutex);
static struct pci_dev *ish_pci_device;

/**********************************/

/**
 * ish_probe - device initialization routine
 *
 * @pdev: pci device structure
 * @ent: entry in ish_pci_tbl
 *
 * returns 0 on success, <0 on failure.
 */
static int ish_probe(struct pci_dev *pdev, const struct pci_device_id *ent)
{
	struct ish_device *ish_dev;
	struct ish_hw *hw;
	int err;
	struct cros_ec_device *ec_dev;

	mutex_lock(&ish_mutex);
	if (ish_pci_device) {
		err = -EEXIST;
		goto end;
	}
	/* enable pci dev */
	err = pci_enable_device(pdev);
	if (err) {
		dev_err(&pdev->dev, "ish: Failed to enable pci device.\n");
		goto end;
	}
	/* set PCI host mastering  */
	pci_set_master(pdev);
	/* pci request regions for ish driver */
	err = pci_request_regions(pdev, KBUILD_MODNAME);
	if (err) {
		dev_err(&pdev->dev, "ish: Failed to get pci regions.\n");
		goto disable_device;
	}

	/* allocates and initializes the ish dev structure */
	ish_dev = ish_dev_init(pdev);
	if (!ish_dev) {
		err = -ENOMEM;
		goto release_regions;
	}
	hw = to_ish_hw(ish_dev);

	/* mapping  IO device memory */
	hw->mem_addr = pci_iomap(pdev, 0, 0);
	if (!hw->mem_addr) {
		dev_err(&pdev->dev, "mapping I/O device memory failure.\n");
		err = -ENOMEM;
		goto free_device;
	}

	ish_pci_device = pdev;

	dev_info(&pdev->dev, "FW status reg. value: %04X ",
		ish_reg_read(ish_dev, IPC_REG_ISH_HOST_FWSTS));

	/* PCI quirk: prevent from being put into D3 state */
	pdev->dev_flags |= PCI_DEV_FLAGS_NO_D3;

	/****************************************************************/
	/****************************************************************/

	ec_dev = devm_kzalloc(&pdev->dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev) {
		err = -ENOMEM;
		goto failed_ec_dev;
	}

	pci_set_drvdata(pdev, ec_dev);
	ish_dev->ec_dev = ec_dev;

	ec_dev->dev = &pdev->dev;
	ec_dev->priv = ish_dev;
	ec_dev->irq = 0;
	ec_dev->phys_name = dev_name(&pdev->dev);
	ec_dev->dev_name = sh_dev_name;
	/* only V3 protocol supported so cmd_xfer disabled.  */
	ec_dev->cmd_xfer = cros_ec_cmd_xfer_ish;
	ec_dev->pkt_xfer = NULL;
	ec_dev->din_size = sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct ec_host_request);

	ish_hw_start(ish_dev);

	/* Wait for one MNG from FW */
	/* wait for response/timeout (1s) */
	dev_dbg(&pdev->dev, "Wait for MNG-1..\n");
	if (ish_response_timed_out(ish_dev)) {
		dev_dbg(&pdev->dev, "No MNG-1..\n");
	} else {
		dev_dbg(&pdev->dev, "Got MNG-1..\n");
		ish_reg_write(ish_dev, IPC_REG_ISH2HOST_DRBL, 0);
	}

	dev_dbg(&pdev->dev, "Wait for MNG-2..\n");
	if (ish_response_timed_out(ish_dev)) {
		dev_dbg(&pdev->dev, "No MNG-2..\n");
	} else {
		dev_dbg(&pdev->dev, "Got MNG-2..\n");
		ish_reg_write(ish_dev, IPC_REG_ISH2HOST_DRBL, 0);
	}


	err = cros_ec_register(ec_dev);
	if (err) {
		dev_warn(&pdev->dev, "couldn't register ec_dev\n");
		goto failed_ec_dev;
	}

	/* enable interrupts after request in cros_ec core */
	mutex_unlock(&ish_mutex);
	dev_info(&pdev->dev, "driver initialization successful.\n");
	return 0;

failed_ec_dev:
	devm_kfree(&pdev->dev, ec_dev);
free_device:
	pci_iounmap(pdev, hw->mem_addr);
	kfree(ish_dev);
release_regions:
	pci_release_regions(pdev);
disable_device:
	pci_disable_device(pdev);
end:
	mutex_unlock(&ish_mutex);
	dev_err(&pdev->dev, "ish: driver initialization failed.\n");
	return err;
}

/**
 * ish_remove - Device Removal Routine
 *
 * @pdev: PCI device structure
 *
 * ish_remove is called by the PCI subsystem to alert the driver
 * that it should release a PCI device.
 */
static void ish_remove(struct pci_dev *pdev)
{
	struct ish_device *dev;
	struct ish_hw *hw;
	struct cros_ec_device *ec_dev;

	ec_dev = pci_get_drvdata(pdev);

	dev = (struct ish_device *)ec_dev->priv;
	if (!dev) {
		dev_err(&pdev->dev, "ish: dev =NULL\n");
		return;
	}

	mutex_lock(&ish_mutex);

	hw = to_ish_hw(dev);

	ish_clr_host_rdy(dev);
	ish_intr_disable(dev);

	pci_disable_msi(pdev);
	pci_iounmap(pdev, hw->mem_addr);
	ish_pci_device = NULL;
	pci_set_drvdata(pdev, NULL);
	kfree(dev->ibuff);
	kfree(dev->obuff);
	kfree(dev);
	pci_release_regions(pdev);
	pci_disable_device(pdev);

	mutex_unlock(&ish_mutex);
}

static struct pci_dev *ish_pci_device;

static const struct pci_device_id ish_pci_tbl[] = {
	{PCI_DEVICE(PCI_VENDOR_ID_INTEL, SKL_DEVICE_ID)},
	{0, }
};

MODULE_DEVICE_TABLE(pci, ish_pci_tbl);

/*
 *  PCI driver structure
 */
static struct pci_driver ish_driver = {
	.name = KBUILD_MODNAME,
	.id_table = ish_pci_tbl,
	.probe = ish_probe,
	.remove = ish_remove,
	.shutdown = ish_remove,
};

module_pci_driver(ish_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ChromeOS EC ISH L2 driver");
