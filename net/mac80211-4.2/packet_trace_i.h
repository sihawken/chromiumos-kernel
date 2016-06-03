/* Copyright */

#ifndef __MAC80211_PACKET_TRACE_I_H
#define __MAC80211_PACKET_TRACE_I_H

#include <linux/kernel.h>
#include <linux/skbuff.h>
#include <linux/spinlock.h>
#include <linux/idr.h>

#include "ieee80211_i.h"

struct packet_trace;

/* packet trace config flags */
#define PT_F_LOG_STA_CTL_CMD	BIT(0)
#define PT_F_LOG_WHEN_TAGGED	BIT(1)
#define PT_F_LOG_PRINT_TOKEN	BIT(2)
#define PT_F_LOG_PRINT_SUCCESS	BIT(3)

/* skb flags */
#define PT_F_TRACE_MGMT		BIT(0)
#define PT_F_TRACE_ETHERTYPE	BIT(1)
#define PT_F_TRACE_FRAMETYPE	BIT(2)
#define PT_F_TRACE		(BIT(0) | BIT(1) | BIT(2))

/**
 * struct packet_trace - cookie structure carrying packet trace tagging
 * information. It's set at TX and RX flow entrance and will be used by
 * subsequent logging calls.
 *
 * @flags: tracing flags
 * @id: information used for logging output
 * @token: used to follow packet and matching TX status
 */
struct packet_trace_cookie {
	u32 flags : 8;
	u32 id    : 8;
	u32 token : 16;
} __packed;

#define MAC80211_PT_MAX_FTYPES		8
#define MAC80211_PT_MAX_STYPES		16
#define MAC80211_PT_MAX_ETYPES		8

/* function prototype that handles predefined frame types */
typedef bool (*ftype_handler)(struct packet_trace *pt,
			      struct sk_buff *skb,
			      bool tx);

#define PT_MATCH_TYPE_NAME_MAX_SZ	15

/**
 * struct pt_match_type - match type info
 *
 * @name: match type string name
 */
struct pt_match_type {
	char name[PT_MATCH_TYPE_NAME_MAX_SZ + 1];
};

/**
 * struct ftype_def - predefined frame type handlers
 *
 * @enable: true if valid
 * @name: frame type name
 * @handler: frame type handler
 */
struct ftype_def {
	bool enable;
	char name[PT_MATCH_TYPE_NAME_MAX_SZ + 1];
	ftype_handler handler;
	u8 id;
};

/**
 * struct sta_def - stations to be traced
 *
 * @enable: true if valid
 * @persistent: add and remove manually, not dynamically
 * @sta_synced: setting synced into structure sta_info
 * @addr: MAC address of station
 */
struct sta_def {
	struct list_head list;
	bool enable;
	bool persistent;
	bool sta_synced;
	u8 addr[ETH_ALEN];
};

/**
 * struct packet_trace - packet trace configuration per phy
 *
 * @flags: global flags
 * @tx_token_counter: tx token generator
 * @rx_token_counter: rx token generator
 * @num_ftypes: number of predefined frame types initialized
 * @ftypes: predefined frame type definiftions
 * @allowed_mgmt_stypes: MGMT subtypes allowed be traced
 * @traced_mgmt_stypes: MGMT subtypes enabled to trace
 * @num_etypes: number of ether types configured
 * @etypes: ether type configuration
 * @num_stations: number of stations configured
 * @stations: station MAC address configuration
 * @local: save the struct ieee80211_local pointer
 */
struct packet_trace {
	u32 flags;
	u16 tx_token_counter;
	u16 rx_token_counter;

	struct idr match_types;
	/* protect match type description lookup idr */
	spinlock_t match_type_lock;

	/* protects packet match configuration */
	spinlock_t match_config_lock;

	/* predefined frame types */
	int num_ftypes;
	struct ftype_def ftypes[MAC80211_PT_MAX_FTYPES];

	/* 802.11 MGMT STYPEs bitmask */
	u16 allowed_mgmt_stypes;
	u16 traced_mgmt_stypes;

	/* ether_types */
	int num_etypes;
	u16 etypes[MAC80211_PT_MAX_ETYPES];
	u8 etypes_id[MAC80211_PT_MAX_ETYPES];

	/* protects configure and lookup pf station_list */
	spinlock_t match_station_lock;
	int num_stations;
	struct list_head station_list;

	struct dentry *debugfsdir;
	void *local;
};

#define PT_MAX_INPUT_SZ	128
#define PT_MAX_ARGC	5

#define PT_LOG_INTERNAL(fmt, ...) pr_debug(fmt, ##__VA_ARGS__)

#define PT_LOG_DRIVER_STR_MAX_SZ	15
#define PT_LOG_STAMAC_STR_MAX_SZ	22
#define PT_LOG_COOKIE_STR_MAX_SZ	30
#define PT_LOG_PREFIX_STR_EXTRA_SZ	30
#define PT_LOG_PREFIX_STR_MAX_SZ	(PT_LOG_DRIVER_STR_MAX_SZ +	\
					PT_LOG_STAMAC_STR_MAX_SZ +	\
					PT_LOG_COOKIE_STR_MAX_SZ +	\
					PT_LOG_PREFIX_STR_EXTRA_SZ)

#define PT_CMD_STATUS_HANDLED	0
#define PT_CMD_STATUS_NOOP	1

/**
 * pt_add_match_type - add idr mapping of match type description
 *
 * @pt: packet trace config
 * @name: string name of match type
 * @id: idr index
 *
 * Return: true if idr successfully added, otherwise false
 */
static bool pt_add_match_type(struct packet_trace *pt,
			      const char *name, u8 *id);

/**
 * pt_remove_match_type - remove idr mapping of match type description
 *
 * @pt: packet trace config
 * @id: idr index to remove
 */
static void pt_remove_match_type(struct packet_trace *pt, u8 id);

/**
 * pt_free_match_types - idr clean up function
 */
static int pt_free_match_types(int id, void *p, void *data);

/**
 * pt_ftype_aton - find index of predefine frame type by name
 *
 * @pt: packet trace config
 * @name: name of predefined frame type
 *
 * Return: frame type index on success, MAC80211_PT_MAX_FTYPES on error
 */
static int pt_ftype_aton(struct packet_trace *pt, const char *name);

/**
 * pt_install_ftype_handler - install predefined frame type handler
 *
 * @pt: packet trace config
 * @name: frame type name
 * @handler: handler
 * @enable: default enable state
 */
static void pt_install_ftype_handler(struct packet_trace *pt,
				     const char *name,
				     ftype_handler handler,
				     bool enable);

/**
 * pt_check_hdr_len - get ieee80211 header length
 *
 * @skb: ieee80211 frame
 *
 * Return: 24 for non-QoS frame, 26 for QoS frame, 0 for other cases
 */
static inline int pt_check_hdr_len(struct sk_buff *skb);

/**
 * pt_check_etype - check if skb matches ether type
 *
 * @skb: ieee80211 frame
 * @etype: ether type in CPU endian
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_etype(struct sk_buff *skb, u16 etype);

/**
 * pt_check_all_etypes - check if skb matches all configured ether type
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @id: if matched, set to index of configured entry
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_all_etypes(struct packet_trace *pt,
				       struct sk_buff *skb,
				       u8 *id);

/**
 * pt_check_arp - predefined ARP frame handler
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @tx: true for TX, false for RX
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_arp(struct packet_trace *pt,
				struct sk_buff *skb,
				bool tx);

/**
 * pt_check_dhcp - predefined DHCP frame handler
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @tx: true for TX, false for RX
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_dhcp(struct packet_trace *pt,
				 struct sk_buff *skb,
				 bool tx);

/**
 * pt_check_eapol - predefined EAPOL frame handler
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @tx: true for TX, false for RX
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_eapol(struct packet_trace *pt,
				  struct sk_buff *skb,
				  bool tx);

/**
 * pt_check_all_ftypes - check all predefined handlers
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @id: if matched, set to index of configured entry
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_check_all_ftypes(struct packet_trace *pt,
				       struct sk_buff *skb,
				       bool tx,
				       u8 *id);

/**
 * pt_set_mgmt_stype - enable or disable MGMT subtype
 *
 * @pt: packet trace config
 * @stype: MGMT subtype index, 0~15
 * @allowed: add or remove
 */
static void pt_set_mgmt_stype(struct packet_trace *pt, int stype,
			      bool allowed);

/**
 * pt_check_mgmt_stype - check all enabled MGMT subtypes
 *
 * @pt: packet trace config
 * @skb: ieee80211 frame
 * @id: if matched, set to index of configured entry
 *
 * Return: true on match, false otherwise
 */
static inline int pt_check_mgmt_stype(struct packet_trace *pt,
				      struct sk_buff *skb,
				      u8 *id);

/**
 * pt_mac_traceable - check if MAC address should be traced
 *
 * @pt: packet trace config
 * @addr: MAC address
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_mac_traceable(struct packet_trace *pt, u8 *addr);

/**
 * pt_set_sta_traceable - Set sta_info trace flag according to
 *                         configured MAC addresses
 *
 * @sta: ieee80211_sta_info
 * @set: true to set, false to clear
 */
static inline void pt_set_sta_traceable(struct sta_info *sta, bool set);

/**
 * pt_sta_traceable - check if sta_info should be traced
 *
 * @pt: packet trace config
 * @addr: MAC address
 *
 * Return: true on match, false otherwise
 */
static inline bool pt_sta_traceable(struct packet_trace *pt,
				    struct sta_info *sta);

/**
 * pt_get_token - get tracing roken
 *
 * @pt: packet trace config
 * @tx: true for TX, false for RX
 *
 * Return: non-zero u16 token
 */
static inline u16 pt_get_token(struct packet_trace *pt, bool tx);

/**
 * ptctrl_show - show current packet trace configuration
 *
 * @seq: seq file pointer
 * @v: private
 *
 * Return: always return 0
 */
static int ptctrl_show(struct seq_file *seq, void *v);

/**
 * ptctrl_write - parse command and configure packet trace
 *
 * @file: file pointer
 * @buf: user space buffer
 * @count: size of buffer
 * @ppos: file position
 *
 * Return: count of input consumed, negative values on error
 */
static ssize_t ptctrl_write(struct file *file, const char __user *buf,
			    size_t count, loff_t *ppos);

/**
 * pt_add_debugfs - add packet trace debugfs entries
 *
 * @local: ieee80211_local pointing to hw
 */
static void pt_add_debugfs(struct ieee80211_local *local);

static bool pt_sprintf_cookie_info(struct ieee80211_local *local,
				   char *s, size_t max_len,
				   struct packet_trace_cookie *cookie);

#ifdef CONFIG_MAC80211_PACKET_TRACE_UNIT_TEST
/**
 * pt_add_unit_test_debugfs - add debugfs entry "pttest'
 *
 * @local: struct ieee80211_local point to hw
 * @ptd: point to uppder directory "packet_trace"
 */
void pt_add_unit_test_debugfs(struct ieee80211_local *local,
			      struct dentry *ptd);
#endif /* CONFIG_MAC80211_PACKET_TRACE_UNIT_TEST */

#endif /* __MAC80211_PACKET_TRACE_I_H */

