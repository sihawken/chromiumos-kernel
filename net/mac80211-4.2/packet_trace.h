/* Copyright */

#ifndef __MAC80211_PACKET_TRACE_H
#define __MAC80211_PACKET_TRACE_H

#include "ieee80211_i.h"

/**
 * DOC: packet trace debugfs interface
 *
 * This is the debugfs interface to configure mac80211 packet trace feature.
 * Two entries will be added for each phyX interface under
 *     /sys/kernel/debug/ieee80211/phyX/packet_trace
 *
 * -rw------- 1 root root 0 Jan  1  1970 ptenable
 * -rw-r--r-- 1 root root 0 Jan  1  1970 ptctrl
 * -r--r--r-- 1 root root 0 Jan  1  1970 pttest
 *
 * "ptenable" is per-phy global control of packe trace tagging and logging.
 * It's default disabled (N). Write "Y" or "1" to enable, write "N" or "0"
 * to disable.
 *
 * "pttest" will be added if CONFIG_MAC80211_PACKET_TRACE_UNIT_TEST defined.
 * It only allows read operation. "cat pttest" will run the unit tests for
 * string parsing functions.
 *
 * "ptctrl" is the config interface. Write command to this file will configure
 * packet trace accordingly. Read this file will shows the current settings.
 *
 * Commands:
 *   add/rem arp - enable/disable ARP check
 *   add/rem eapol - enable/disable EAPOL check
 *
 *   add/rem mgmt # - enable/disable check for MGMT subtype #
 *
 *   add/rem ether 0x#### - enable/disable check for ether type 0x####
 *
 *   add/rem sta ##:##:##:##:##:## - enable/disable check for station with
 *                                   MAC address ##:##:##:##:##:##
 *   add/rem psta ##:##:##:##:##:## - enable/disable check for station with
 *                                    MAC address ##:##:##:##:##:##
 *
 * NOTE: "sta" command is issued by user space packet trace controller
 *       dynamically during runtime. "psta" command is to be issued on
 *       command line manually to serve for forced debugging purpose.
 *
 * Example:
 *   echo "add eapol" > ptctrl
 *   echo "rem arp" > ptctrl
 *   echo "add mgmt 0" > ptctrl
 *   echo "add ether 0x0806" > ptctrl
 *   echo "add sta 11:22:33:44:55:66" > ptctrl
 *   echo "add psta aa:bb:cc:dd:ee:ff" > ptctrl
 *
 * # cat ptctrl
 * Packet trace debug settings
 *
 * Predefined frame types: [2/8]
 *   arp : disabled
 *   dhcp : enabled
 *   eapol : enabled
 *
 * 802.11 MGMT Subtypes:
 *   ASSOC_REQ
 *
 * Ether Types: [1/8]
 *   0x0806
 *
 * Station MAC addresses: [2/16]
 *  [ 1] 11:22:33:44:55:66
 *  [ 2] aa:bb:cc:dd:ee:ff (P)
 *
 *  (P) persistent
 *  (S) station is active in mac80211
 */

#ifdef CONFIG_MAC80211_PACKET_TRACE

/**
 * packet_trace_init - initialize packet trace configuration
 *
 * @local: ieee80211_local pointing to hw
 *
 * Return: 0 on success, other on failure
 */
int packet_trace_init(struct ieee80211_local *local);

/**
 * packet_trace_init - de-initialize packet trace configuration
 *
 * @local: ieee80211_local pointing to hw
 */
void packet_trace_exit(struct ieee80211_local *local);

/**
 * packet_trace_sta_alloc - notify packet trace on sta_info alloc
 *
 * @sta: sta_info
 */
void packet_trace_sta_alloc(struct sta_info *sta);

/**
 * packet_trace_sta_free - notify packet trace on sta_info free
 *
 * @sta: sta_info
 */
void packet_trace_sta_free(struct sta_info *sta);

/**
 * packet_trace_set_tx_info - tag transmit skb for tracing
 *
 * @local: ieee80211_local pointing to hw
 * @sta: ieee80211_sta_info, could be NULL or ERR
 * @skb: skb to be sent
 */
void packet_trace_set_tx_info(struct ieee80211_local *local,
			      struct sta_info *sta,
			      struct sk_buff *skb);

/**
 * packet_trace_set_rx_status - tag received skb for tracing
 *
 * @local: ieee80211_local pointing to hw
 * @sta: ieee80211_sta_info, could be NULL or ERR
 * @skb: skb to be sent
 */
void packet_trace_set_rx_status(struct ieee80211_local *local,
				struct sta_info *sta,
				struct sk_buff *skb);

/**
 * packet_trace_tx_skb_traced - Test if tx skb is being traced
 *
 * @skb: ieee80211 frame
 *
 * Return: true if being traced, false if not
 */
inline bool packet_trace_tx_skb_traced(struct sk_buff *skb);

/**
 * packet_trace_tx_status_traced - Test if tx status is being traced
 *
 * @skb: ieee80211 frame
 *
 * Return: true if being traced, false if not
 */
#define packet_trace_tx_status_traced(skb)	\
	packet_trace_tx_skb_traced(skb)

/**
 * packet_trace_rx_status_traced - Test if rx status is being traced
 *
 * @skb: ieee80211 frame
 *
 * Return: true if being traced, false if not
 */
inline bool packet_trace_rx_status_traced(struct sk_buff *skb);

/**
 * packet_trace_tx_log_dbg - log tx result
 *
 * @local: ieee80211_local point to hw
 * @skb: ieee80211 frame
 * @result: ieee80211_tx_result
 * @driver: driver name
 */
void packet_trace_tx_log_dbg(struct ieee80211_local *local,
			     struct sk_buff *skb,
			     ieee80211_tx_result result,
			     const char *driver,
			     const char *fmt, ...);

/**
 * packet_trace_tx_status_log_dbg - log tx status
 *
 * @local: ieee80211_local point to hw
 * @skb: ieee80211 frame
 * @driver: driver name
 */
void packet_trace_tx_status_log_dbg(struct ieee80211_local *local,
				    struct sk_buff *skb,
				    const char *driver,
				    const char *fmt, ...);

/**
 * packet_trace_rx_status_log_dbg - log rx status
 *
 * @local: ieee80211_local point to hw
 * @skb: ieee80211 frame
 * @result: ieee80211_rx_result
 * @driver: driver name
 */
void packet_trace_rx_status_log_dbg(struct ieee80211_local *local,
				    struct sk_buff *skb,
				    ieee80211_rx_result result,
				    const char *driver,
				    const char *fmt, ...);

#define LOCAL_DRIVER_STRING(local)		\
	dev_driver_string(wiphy_dev((local)->hw.wiphy))

#define PACKET_TRACE_TX(skb)			\
	packet_trace_tx_skb_traced(skb)

#define PACKET_TRACE_TX_STATUS(skb)		\
	packet_trace_tx_status_traced(skb)

#define PACKET_TRACE_RX_STATUS(skb)		\
	packet_trace_rx_status_traced(skb)

#define PACKET_LOG_TX_DBG(tx, result, fmt, ...)				\
	packet_trace_tx_log_dbg((tx)->local, (tx)->skb, result,		\
				(tx)->sdata ? (tx)->sdata->name		\
				: LOCAL_DRIVER_STRING((tx)->local),	\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_SDATA_DBG(sdata, skb, result, fmt, ...)	\
	packet_trace_tx_log_dbg((sdata)->local, skb, result,	\
				(sdata)->name,			\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_STA_DBG(sta, skb, result, fmt, ...)	\
	packet_trace_tx_log_dbg((sta)->local, skb, result,	\
				(sta)->sdata->name,		\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_LOCAL_DBG(local, skb, result, fmt, ...)	\
	packet_trace_tx_log_dbg(local, skb, result,		\
				LOCAL_DRIVER_STRING(local),	\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_STATUS_SDATA_DBG(sdata, skb, fmt, ...)	\
	packet_trace_tx_status_log_dbg((sdata)->local, skb,	\
				(sdata)->name,			\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_STATUS_STA_DBG(sta, skb, fmt, ...)	\
	packet_trace_tx_status_log_dbg((sta)->local, skb,	\
				(sta)->sdata->name,		\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_TX_STATUS_LOCAL_DBG(local, skb, fmt, ...)	\
	packet_trace_tx_status_log_dbg(local, skb,		\
				LOCAL_DRIVER_STRING(local),	\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_RX_DBG(rx, result, fmt, ...)				\
	packet_trace_rx_status_log_dbg((rx)->local, (rx)->skb, result,	\
				(rx)->sdata ? (rx)->sdata->name		\
				: LOCAL_DRIVER_STRING((rx)->local),	\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_RX_SDATA_DBG(sdata, skb, result, fmt, ...)		\
	packet_trace_rx_status_log_dbg((sdata)->local, skb, result,	\
				(sdata)->name,				\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_RX_STA_DBG(sta, skb, result, fmt, ...)		\
	packet_trace_rx_status_log_dbg((sta)->local, skb, result,	\
				(sta)->sdata->name,			\
				fmt, ##__VA_ARGS__)

#define PACKET_LOG_RX_LOCAL_DBG(local, skb, result, fmt, ...)		\
	packet_trace_rx_status_log_dbg(local, skb, result,		\
				LOCAL_DRIVER_STRING(local),		\
				fmt, ##__VA_ARGS__)

#endif /* CONFIG_MAC80211_PACKET_TRACE */

#endif /* __MAC80211_PACKET_TRACE_H */

