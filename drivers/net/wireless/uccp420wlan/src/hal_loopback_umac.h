/*HEADER**********************************************************************
******************************************************************************
***
*** Copyright (c) 2011, 2012, 2013, 2014 Imagination Technologies Ltd.
*** All rights reserved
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
*** File Name  : hal_loopback_umac.h
***
*** File Description:
*** This file contains the definitions specific to HOSPORT comms
***
******************************************************************************
*END**************************************************************************/

#ifndef _UCCP420WLAN_HAL_loopback_H_
#define _UCCP420WLAN_HAL_loopback_H_

#if defined(__cplusplus)
extern "C"
{
#endif /* __cplusplus */

struct hal_priv {
	/* UCCP and GRAM mappings */
	unsigned long uccp_mem_addr;
	unsigned long gram_mem_addr;
	unsigned long shm_offset;
	/* TX */
	struct sk_buff_head txq;
	struct tasklet_struct tx_tasklet;
	unsigned short cmd_cnt;
	/* RX */
	struct sk_buff_head rxq;
	struct tasklet_struct rx_tasklet;
	unsigned short event_cnt;
	msg_handler rcv_handler;
};

struct hal_hdr {
	/*! 0xffffffff - hal command or hal event
	 *  0x0 - lmac command or lmac event
	 */
	unsigned int id;

	/*! Data pointer of commands with payload
	 *  this field is valid only if descriptor id
	 *  of command header is set to some value
	 *  other.
	 */

	unsigned int data_ptr;
} __packed;

struct hal_rx_pkt_info {
	/* Rx descriptor */
	unsigned int rx_pkt_desc;
	unsigned int rx_pkt_ptr;
} __packed;

struct hal_rx_command {
	unsigned int rx_pkt_cnt;
	struct hal_rx_pkt_info rx_pkt[16];
} __packed;

struct cmd_hal {
	struct hal_hdr hdr;
	struct hal_rx_command rx_pkt_data;
} __packed;

struct event_hal {
	struct hal_hdr hdr;
	unsigned int rx_pkt_cnt;
	unsigned int rx_pkt_desc[16];
} __packed;


int _uccp420wlan_80211if_init(void);
void _uccp420wlan_80211if_exit(void);

#if defined(__cplusplus)
}
#endif /* __cplusplus */

#endif /* _UCCP420WLAN_HAL_loopback_H_ */

/* EOF */
