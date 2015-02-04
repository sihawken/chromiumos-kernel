/*
 * Cyclic dma support for the Marvell 61xx CDMA Controller
 *
 * Derived from drivers/dma/TBD
 *
 * Copyright (C) 2007-2008 Atmel Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#include <linux/delay.h>
#include <linux/dmaengine.h>
#include <linux/dma-mapping.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/stat.h>
#include <linux/jiffies.h>
#include <asm/system.h>
#include <asm/atomic.h>
#include "cdma.h"

#define CYCLIC_DEBUG

/*
 * This provides cyclic dma support for the Marvell Central DMA Controller
 * used in the Marvell 88PA61x0.
 */


/**
 * mv61vc_cyclic_dma_tasklet_handler - provides cyclic support to tasklet handler
 * @mv61p: top physical dma control structure
 * @mv61v: top virtual dma control structure
 * @mv61vc: virtual channel control structure
 *
 * Called from mv61_dma_tasklet() in bottom half context.
 * Call with mv61p->biglock released.
 * Call with mv61vc->lock released.
 */
void mv61vc_cyclic_dma_tasklet_handler(struct mv61_dma 	*mv61p,
				struct mv61_vdma	*mv61v,
				struct mv61_vdma_chan	*mv61vc)
{
}

/*
 * mv61vc_prep_dma cyclic - dmaengine API for preparing cyclic dma transaction
 * @chan: dmaengine API subset of channel control structure
 * @buf_addr: buffer physical address
 * @buf_len: buffer total buffer length in bytes 
 * @period_len: bytes to transfer before callback 
 * @direction: dma direction defined by linux/dma_mapping.h
 *
 * Note: The hardware requires the first descriptor to be directly loaded by
 * software, and the transaction descriptor was never intended to be auto-loaded.
 * To retrofit cyclic support with minimal disruption to existing code,
 * an extra struct mv61_chain link descriptor is added at the end of the chain
 * to replace the initial descriptor. 
 * For example, the run sequence will be:
 * T->B->C->D->A->B->C->D->A->B->C->D, etc.
 * T = directly loaded transaction descriptor, dma from buf_addr, links to B
 * B = auto loaded link descriptor,dma from buf_addr + (1 * period), links to C
 * C = auto loaded link descriptor, dma from buf_addr + (2 * period), links to D
 * D = auto loaded link descriptor, dma from buf_addr + (3 * period), links to A
 * A = auto loaded link descriptor, dma from buf_addr, links to B
 */
struct dma_async_tx_descriptor *
mv61vc_prep_dma_cyclic(struct dma_chan *chan, 
				dma_addr_t buf_addr, size_t buf_len,
				size_t period_len, 
				enum dma_transfer_direction direction,
				unsigned long flags, void *context)
{
	return NULL;
}
