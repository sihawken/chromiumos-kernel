/*HEADER**********************************************************************
******************************************************************************
***
*** Copyright (c) 2011, 2012, 2013, 2014 Imagination Technologies Ltd.
***
*** This program is free software; you can redistribute it and/or
*** modify it under the terms of the GNU General Public License
*** as published by the Free Software Foundation; either version 2
*** of the License, or (at your option) any later version.
***
*** This program is distributed in the hope that it will be useful,
*** but WITHOUT ANY WARRANTY; without even the implied warranty of
*** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*** GNU General Public License for more details.
***
*** You should have received a copy of the GNU General Public License
*** along with this program; if not, write to the Free Software
*** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
*** USA.
***
*** File Name  : hal_loopback.c
***
*** File Description:
*** This file contains the source functions of HAL IF for loopback+shared
*** memmory based communications
******************************************************************************
*END**************************************************************************/

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/interrupt.h>
#include <linux/skbuff.h>
#include <linux/slab.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/platform_device.h>
#include <asm/unaligned.h>
#include "core.h"
#include "hal_loopback_umac.h"

static struct hal_priv *hpriv;
static const char *hal_name = "UCCP420_WIFI_HAL";
struct sk_buff *beacon_skb;
struct bssres *beacon_info;

#define COMMAND_START_MAGIC 0xDEAD
#define UMAC_SUCCESS 0
#define UMAC_FAILURE -1


int reset_hal_params(void)
{
	hpriv->cmd_cnt = COMMAND_START_MAGIC;
	hpriv->event_cnt = 0;
	return 0;
}


static void tx_tasklet_fn(unsigned long data)
{
	struct hal_priv *priv = (struct hal_priv *)data;
	struct sk_buff *skb, *rx_skb, *tx_data = NULL;
	struct host_mac_msg_hdr *hdr, hdr_event_done;
	struct host_event_reset_complete reset_comp;
	struct umac_event_tx_done tx_done;
	struct cmd_tx_ctrl tx;
	struct wlan_rx_pkt rx_hdr;
	struct cmd_scan *scan_req;
	struct host_event_scanres *scan_result;
	unsigned int scan_res_len = 0;
	u64 tstamp = get_jiffies_64();
	__u16 fc;

	while ((skb = skb_dequeue(&priv->txq))) {
#ifdef CONFIG_HAL_DEBUG
		pr_debug("%s: xmit dump\n", hal_name);
		print_hex_dump(KERN_DEBUG, "  ", DUMP_PREFIX_OFFSET, 16, 1,
				skb->data, skb->len, 1);
#endif

		hdr = (struct host_mac_msg_hdr *)skb->data;

		if (hdr->id == UMAC_CMD_RESET) {
			rx_skb = alloc_skb(sizeof(reset_comp), GFP_ATOMIC);

			reset_comp.hdr.id = UMAC_EVENT_RESET_COMPLETE;
			memcpy(reset_comp.version, "4.1.2", 6);

			memcpy(skb_put(rx_skb, sizeof(reset_comp)), &reset_comp,
			       sizeof(struct host_event_reset_complete));

			skb_queue_tail(&priv->rxq, rx_skb);
			tasklet_schedule(&priv->rx_tasklet);
		} else if (hdr->id == UMAC_CMD_TX) {
			/* Loopback the Txed skb to RX */
			struct hal_hdr *hal_hdr = (struct hal_hdr *)skb->data;

			/* COPY THEM: As these will be freed after the tx
			 * complete
			 */
			if (hal_hdr->data_ptr)
				tx_data = skb_copy((void *)(hal_hdr->data_ptr),
						   GFP_ATOMIC);

			memcpy(&tx, (struct cmd_tx_ctrl *)skb->data,
						sizeof(struct cmd_tx_ctrl));

			/* Send TX_DONE First */
			rx_skb = alloc_skb(sizeof(struct umac_event_tx_done),
					   GFP_ATOMIC);

			memset(&tx_done, 0, sizeof(tx_done));
			tx_done.hdr.id = UMAC_EVENT_TX_DONE;
			tx_done.frm_status = UMAC_EVENT_TX_DONE_SUCCESS;
			tx_done.retries_num = 0;
			tx_done.queue = tx.queue_num;
			tx_done.buff_pool_id[0] = tx.token_id;
			tx_done.tx_done_event_cnt = 1; /* ??? Check*/
			tx_done.rate = tx.rate[0];

			memcpy((struct umac_event_tx_done *)skb_put(rx_skb,
				sizeof(struct umac_event_tx_done)), &tx_done,
				sizeof(struct umac_event_tx_done));

			skb_queue_tail(&priv->rxq, rx_skb);
			tasklet_schedule(&priv->rx_tasklet);

			/* Fetch the SKB based on the hal_priv_data */
			if (tx_data) {
				struct ieee80211_hdr *wlan_hdr = NULL;

				wlan_hdr = (struct ieee80211_hdr
					    *)tx_data->data;
				fc = wlan_hdr->frame_control;

				/* HDR + PAYLOAD LEN */
				if (ieee80211_is_beacon(fc)) {
					/* Store and Drop the BCN info to pass
					 * it up during scanning
					 * * i.e., when driver is in SCANNING
					 * state.
					 */
					beacon_skb = skb_copy(tx_data,
							      GFP_ATOMIC);
				} else {
					rx_skb = alloc_skb(sizeof(rx_hdr) +
							   (tx.pkt_length),
							   GFP_ATOMIC);

					memset(&rx_hdr,
					       0,
					       sizeof(struct wlan_rx_pkt));

					rx_hdr.hdr.id = UMAC_EVENT_RX;
					rx_hdr.pkt_length = tx.pkt_length;
					/* MIC Success */
					rx_hdr.rx_pkt_status = 0;
#ifndef RATE_ALGO
					rx_hdr.nss = 1; /* HT */
					rx_hdr.rate_or_mcs = tx.rate[0];

					/* First Rate */
					rx_hdr.rate_flags |= tx.rate_flags[0];

					/*First Rate format*/
#else
#ifdef CONFIG_VHT_SUPPORT
					/* VHT*/
					rx_hdr.nss = 2;
					/* VHT MCS9*/
					rx_hdr.rate_or_mcs = 0x89;
					/* VHT format*/
					rx_hdr.rate_flags |= 0x10;
					/* 80MHz BW*/
					rx_hdr.rate_flags |= 0x20;
#else
					/* HT*/
					rx_hdr.nss = 1;
					/* First Rate*/
					rx_hdr.rate_or_mcs = 0x87;
					/* HT Format*/
					rx_hdr.rate_flags |= 0x08;
					/*40MHz Width*/
					rx_hdr.rate_flags |= 0x02;

#endif
#endif
					/* Copy the dummy header */
					memcpy(skb_put(rx_skb, sizeof(rx_hdr)),
					       &rx_hdr, sizeof(rx_hdr));

					/* Rx Control Information*/
					/* Copy the Data from the Tx*/
					memcpy(skb_put(rx_skb, tx.pkt_length),
					       tx_data->data, tx.pkt_length);

					skb_queue_tail(&priv->rxq, rx_skb);

					tasklet_schedule(&priv->rx_tasklet);
				}

				dev_kfree_skb_any(tx_data);
				tx_data = NULL;
			}
	 } else {
		/* Send ACK to the HOST*/
		rx_skb = alloc_skb(sizeof(struct host_mac_msg_hdr), GFP_ATOMIC);

		hdr_event_done.id = UMAC_EVENT_COMMAND_PROC_DONE;

		memcpy(skb_put(rx_skb, sizeof(struct host_mac_msg_hdr)),
		       &hdr_event_done, sizeof(struct host_mac_msg_hdr));

		skb_queue_tail(&priv->rxq, rx_skb);

		tasklet_schedule(&priv->rx_tasklet);

		if (hdr->id == UMAC_CMD_SCAN) {
			scan_req = (struct cmd_scan *) skb->data;

			if (beacon_skb == NULL) {
				/* TODO:
				 * Implement a retry mechanism where in we wait
				 * for some more time for beacons, instead of
				 * returning empty scan results for first time
				 */
				pr_debug("%s:%d No Beacon Received return 0 scan results\n",
					__func__, __LINE__);

				scan_res_len = sizeof(*scan_result) +
					       1 * sizeof(struct bssres) +
					       0; /*0 BSSes*/

				scan_result = kmalloc(scan_res_len, GFP_ATOMIC);

				/* Scan results header*/
				scan_result->hdr.id = UMAC_EVENT_SCAN_COMPLETE;
				scan_result->if_index = scan_req->if_index;
				scan_result->status_code = UMAC_FAILURE;
				scan_result->scanres_len = 0;

				/* Not used currently*/
				scan_result->no_of_bss = 0;

				/* We support only 1 scan result in loopback*/
				scan_result->more_results = 0;
				scan_result->bss_res[0] = 0; /* Empty..so NULL*/
			} else {
				/*Send the beacons first & then scan complete*/
				rx_skb = alloc_skb(sizeof(struct wlan_rx_pkt) +
						   beacon_skb->len,
						   GFP_ATOMIC);

				memset(&rx_hdr, 0, sizeof(struct wlan_rx_pkt));

				rx_hdr.hdr.id = UMAC_EVENT_RX;
				rx_hdr.pkt_length = beacon_skb->len;
				rx_hdr.rx_pkt_status = 0;/*MIC Success*/

				/* No tx info available and also as it is scan
				 * not data, just hard code these values to VHT
				 */
#ifdef CONFIG_VHT_SUPPORT
				rx_hdr.nss = 2;    /* VHT*/
				rx_hdr.rate_or_mcs = 0x89; /* First Rate */
				rx_hdr.rate_flags |= 0x10; /* VHT Format */
				rx_hdr.rate_flags |= 0x20; /* 80MHz Width */
#else
				rx_hdr.nss = 1; /* HT */
				rx_hdr.rate_or_mcs = 0x87; /* First Rate */
				rx_hdr.rate_flags |= 0x08; /* HT Format */
				rx_hdr.rate_flags |= 0x02; /* 40MHz Width */
#endif
				tstamp = get_jiffies_64();
				memcpy(rx_hdr.timestamp, &tstamp, 8);

				/*Copy the dummy header */
				memcpy(skb_put(rx_skb,
					       sizeof(struct wlan_rx_pkt)),
				       &rx_hdr,
				       sizeof(struct wlan_rx_pkt));

				/* Rx Control Information*/
				/* Copy the data from the Tx*/
				memcpy(skb_put(rx_skb, beacon_skb->len),
				       beacon_skb->data, beacon_skb->len);

				skb_queue_tail(&priv->rxq, rx_skb);

				tasklet_schedule(&priv->rx_tasklet);

				dev_kfree_skb_any(beacon_skb);

				beacon_skb = NULL;

				/* Do we need cache it (or) let the latest
				 * beacon update this??
				 */
				/* Send the Scan Complete now */
				scan_res_len = sizeof(*scan_result) +
					       1 * sizeof(struct bssres) +
					       0; /* 0 BSSes */

				scan_result = kmalloc(scan_res_len, GFP_ATOMIC);

				/*Scan Results Header*/
				scan_result->hdr.id = UMAC_EVENT_SCAN_COMPLETE;
				scan_result->if_index = scan_req->if_index;
				scan_result->status_code = UMAC_SUCCESS;
				/* Not used currently*/
				scan_result->scanres_len = 0;
				/* We support only 1 scan result in loopback*/
				scan_result->no_of_bss = 0;
				scan_result->more_results = 0;
				scan_result->bss_res[0] = 0; /* Empty..so NULL*/
			}

			rx_skb = alloc_skb(scan_res_len, GFP_ATOMIC);

			memcpy(skb_put(rx_skb, scan_res_len), scan_result,
				scan_res_len);

			kfree(scan_result);

			skb_queue_tail(&priv->rxq, rx_skb);
			tasklet_schedule(&priv->rx_tasklet);
		} else {
			pr_debug("%s: its not RESET/TX so dropping command. ID = %d\n",
				 hal_name, hdr->id);

			dev_kfree_skb_any(skb);
			continue; /* Look for other messages*/
		}
	}
}


static void loopback_send(struct hal_priv *priv,
			  struct sk_buff *skb)
{
	skb_queue_tail(&priv->txq, skb);
	tasklet_schedule(&priv->tx_tasklet);
}


static void  hal_send(void *nwb,
		      unsigned char rcv_mod_id,
		      unsigned char send_mod_id,
		      void *dataptr)
{
	struct sk_buff *skb = (struct sk_buff *)nwb;

	if (dataptr) {
		struct hal_hdr *hdr = (struct hal_hdr *)(skb->data);
		hdr->data_ptr = (unsigned int)dataptr;
	}

	loopback_send(hpriv, skb);
}


static void rx_tasklet_fn(unsigned long data)
{
	struct hal_priv *priv = (struct hal_priv *)data;
	struct sk_buff  *skb;
	while ((skb = skb_dequeue(&priv->rxq))) {
#ifdef CONFIG_HAL_DEBUG
		pr_debug("%s: recv dump\n", hal_name);
		print_hex_dump(KERN_DEBUG, " ", DUMP_PREFIX_OFFSET, 16, 1,
			       skb->data, skb->len, 1);
#endif
		priv->rcv_handler(skb, LMAC_MOD_ID);
	}
}


static void hal_register_callback(msg_handler handler,
				  unsigned char mod_id)
{
	hpriv->rcv_handler = handler;
}


int hal_start(struct proc_dir_entry *main_dir_entry)
{
	return 0;
}


int hal_stop(struct proc_dir_entry *main_dir_entry)
{
	return 0;
}

static int hal_deinit(void)
{
	struct sk_buff *skb;

	_uccp420wlan_80211if_exit();

	/* Kill the HAL tasklet */
	tasklet_kill(&hpriv->tx_tasklet);
	tasklet_kill(&hpriv->rx_tasklet);

	while ((skb = skb_dequeue(&hpriv->rxq)))
		dev_kfree_skb_any(skb);

	while ((skb = skb_dequeue(&hpriv->txq)))
		dev_kfree_skb_any(skb);

	kfree(hpriv);
	return 0;
}


static int hal_init(void)
{
	hpriv = kzalloc(sizeof(struct hal_priv), GFP_KERNEL);

	if (!hpriv)
		return -ENOMEM;

	/* Intialize HAL tasklets */
	tasklet_init(&hpriv->tx_tasklet, tx_tasklet_fn, (unsigned long)hpriv);
	tasklet_init(&hpriv->rx_tasklet, rx_tasklet_fn, (unsigned long)hpriv);

	skb_queue_head_init(&hpriv->rxq);
	skb_queue_head_init(&hpriv->txq);

	if (_uccp420wlan_80211if_init() < 0) {
		pr_err("%s: wlan_init failed\n", hal_name);
		_uccp420wlan_80211if_exit();
		kfree(hpriv);
		return -ENOMEM;
	}

	hpriv->cmd_cnt = COMMAND_START_MAGIC;
	hpriv->event_cnt = 0;

	return 0;
}


int init_bufs(unsigned int tx_bufs,
	      unsigned int rx_bufs,
	      unsigned int max_data_size)
{
	int count = 0;

	for (count = 0; count < rx_bufs; count++)
		/*TODO: Allocate SKBS, keep a map of the skbs*/

	return 0;
}


void deinit_bufs(void)
{
	return;
}


int hal_map_tx_buf(int pkt_desc,
		   unsigned char *data,
		   int len)
{
	return 0;
}


int hal_unmap_tx_buf(int pkt_desc)
{
	return 0;
}


static int hal_init_bufs(unsigned int tx_bufs,
			 unsigned int rx_bufs,
			 unsigned int max_data_size)
{
	return 0;
}


static void hal_deinit_bufs(void)
{
	return;
}


struct hal_ops_tag  hal_ops = {
	.init = hal_init,
	.deinit	= hal_deinit,
	.start = hal_start,
	.stop = hal_stop,
	.register_callback = hal_register_callback,
	.send = hal_send,
	.init_bufs = hal_init_bufs,
	.deinit_bufs = hal_deinit_bufs,
	.map_tx_buf = hal_map_tx_buf,
	.unmap_tx_buf = hal_unmap_tx_buf,
};


static int __init loopback_init(void)
{
	return hal_ops.init();
}


static void __exit loopback_exit(void)
{
	hal_ops.deinit();
}


MODULE_LICENSE("GPL");
MODULE_AUTHOR("Imagination Technologies");
MODULE_DESCRIPTION("HW SIM Driver for IMG UCCP420 WiFi solution");

module_init(loopback_init);
module_exit(loopback_exit);
