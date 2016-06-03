/* Copyright */
#include <linux/kernel.h>
#include <linux/ctype.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/etherdevice.h>
#include <linux/ip.h>
#include <linux/udp.h>
#include <linux/bitops.h>
#include <linux/export.h>
#include <linux/debugfs.h>
#include <net/cfg80211.h>
#include <net/mac80211.h>
#include <net/ip.h>

#include "ieee80211_i.h"
#include "packet_trace_i.h"
#include "packet_trace_util_i.h"
#include "packet_trace.h"

static bool pt_add_match_type(struct packet_trace *pt,
			      const char *name, u8 *id)
{
	int mid;
	unsigned long flags;
	struct pt_match_type *match_type;

	match_type = kzalloc(sizeof(*match_type), GFP_KERNEL);
	if (!match_type)
		return false;
	strncpy(match_type->name, name, PT_MATCH_TYPE_NAME_MAX_SZ);

	spin_lock_irqsave(&pt->match_type_lock, flags);
	mid = idr_alloc(&pt->match_types, match_type, 1, 0x100, GFP_ATOMIC);
	spin_unlock_irqrestore(&pt->match_type_lock, flags);

	if (mid < 0) {
		kfree(match_type);
		return false;
	}

	*id = mid;

	return true;
}

static void pt_remove_match_type(struct packet_trace *pt, u8 id)
{
	unsigned long flags;
	struct pt_match_type *match_type;

	spin_lock_irqsave(&pt->match_type_lock, flags);
	match_type = idr_find(&pt->match_types, id);
	if (match_type)
		idr_remove(&pt->match_types, id);
	spin_unlock_irqrestore(&pt->match_type_lock, flags);

	kfree(match_type);
}

static int pt_free_match_types(int id, void *p, void *data)
{
	kfree(p);
	return 0;
}

/* name of MGMT subtypes */
static char *pt_mtype_str[16] = {
	"ASSOC_REQ",
	"ASSOC_RESP",
	"REASSOC_REQ",
	"REASSOC_RESP",
	"PROBE_REQ",
	"PROBE_RESP",
	"TIMING_ADV",
	"Rsvd 7",
	"BEACON",
	"ATIM",
	"DISASSOC",
	"AUTH",
	"DEAUTH",
	"ACTION",
	"ACTION_NOACK",
	"Rsvd F"
};

/* Internal functions */

static int pt_ftype_aton(struct packet_trace *pt, const char *name)
{
	int i = 0;

	while (i < MAC80211_PT_MAX_FTYPES && pt->ftypes[i].handler) {
		if (!strcasecmp(name, pt->ftypes[i].name))
			return i;
		i++;
	}

	return MAC80211_PT_MAX_FTYPES;
}

static void pt_install_ftype_handler(struct packet_trace *pt,
				     const char *name,
				     ftype_handler handler,
				     bool enable)
{
	struct ftype_def *pftype;
	int index;
	u8 id;

	if (pt->num_ftypes == MAC80211_PT_MAX_FTYPES)
		return;

	index = pt_ftype_aton(pt, name);

	if (index < MAC80211_PT_MAX_FTYPES)
		return;

	if (pt_add_match_type(pt, name, &id)) {
		pftype = &pt->ftypes[pt->num_ftypes];
		pt->num_ftypes++;

		strncpy(pftype->name, name, PT_MATCH_TYPE_NAME_MAX_SZ);
		pftype->name[PT_MATCH_TYPE_NAME_MAX_SZ] = '\0';
		pftype->handler = handler;
		pftype->enable = enable;
		pftype->id = id;
	}
}

static inline int pt_check_hdr_len(struct sk_buff *skb)
{
	const struct ieee80211_hdr *hdr = (void *)skb->data;
	__le16 fc = hdr->frame_control;
	int hdr_len;

	if (ieee80211_has_a4(fc))
		return 0;

	if (ieee80211_is_data_qos(fc))
		hdr_len = 26;
	else
		hdr_len = 24;

	if (skb->len <= hdr_len)
		return 0;

	return hdr_len;
}

static inline bool pt_check_etype(struct sk_buff *skb, u16 etype)
{
	u16 skb_etype;
	int hdr_len = pt_check_hdr_len(skb);

	if (hdr_len) {
		if (skb->len < hdr_len + 8)
			return false;

		skb_etype = be16_to_cpu(*(__be16 *)&skb->data[hdr_len + 6]);
		if (skb_etype == etype)
			return true;
	}

	return false;
}

static inline bool pt_check_all_etypes(struct packet_trace *pt,
				       struct sk_buff *skb,
				       u8 *id)
{
	u16 skb_etype;
	int hdr_len = pt_check_hdr_len(skb);
	int i;

	if (hdr_len) {
		if (skb->len < hdr_len + 8)
			return false;

		skb_etype = be16_to_cpu(*(__be16 *)&skb->data[hdr_len + 6]);

		spin_lock(&pt->match_config_lock);
		for (i = 0; i < MAC80211_PT_MAX_ETYPES; i++) {
			if (pt->etypes[i] && (pt->etypes[i] == skb_etype)) {
				*id = pt->etypes_id[i];
				spin_unlock(&pt->match_config_lock);
				return true;
			}
		}
		spin_unlock(&pt->match_config_lock);
	}

	return false;
}

static inline bool pt_check_arp(struct packet_trace *pt,
				struct sk_buff *skb,
				bool tx)
{
	return pt_check_etype(skb, ETH_P_ARP); /* 0x0806 */
}

static inline bool pt_check_eapol(struct packet_trace *pt,
				  struct sk_buff *skb,
				  bool tx)
{
	return pt_check_etype(skb, ETH_P_PAE); /* 0x888E */
}

/* bootp_pktstructure and recv validation of BOOTP/DHCP frame is
 * borrowed from net/ipv4/ipconfig.c
 */
struct bootp_pkt {		/* BOOTP packet format */
	struct iphdr iph;	/* IP header */
	struct udphdr udph;	/* UDP header */
	u8 op;			/* 1=request, 2=reply */
	u8 htype;		/* HW address type */
	u8 hlen;		/* HW address length */
	u8 hops;		/* Used only by gateways */
	__be32 xid;		/* Transaction ID */
	__be16 secs;		/* Seconds since we started */
	__be16 flags;		/* Just what it says */
	__be32 client_ip;	/* Client's IP address if known */
	__be32 your_ip;		/* Assigned IP address */
	__be32 server_ip;	/* (Next, e.g. NFS) Server's IP address */
	__be32 relay_ip;	/* IP address of BOOTP relay */
	u8 hw_addr[16];		/* Client's HW address */
	u8 serv_name[64];	/* Server host name */
	u8 boot_file[128];	/* Name of boot file */
	u8 exten[312];		/* DHCP options / BOOTP vendor extensions */
};

#define DHCP_SERVER_PORT	67
#define DHCP_CLIENT_PORT	68

static inline bool pt_check_dhcp(struct packet_trace *pt,
				 struct sk_buff *skb,
				 bool tx)
{
	int hdr_len = pt_check_hdr_len(skb);
	struct bootp_pkt *b;
	struct iphdr *h;
	int etype;

	if (!hdr_len)
		return false;

	b = (struct bootp_pkt *)&skb->data[hdr_len + 8];
	h = &b->iph;

	if (skb->len < hdr_len + 8 + sizeof(*b) - sizeof(b->exten))
		return false;

	etype = (skb->data[hdr_len + 6] << 8) + skb->data[hdr_len + 7];

	if (etype != ETH_P_IP ||
	    h->version != 4 ||
	    h->ihl != 5 ||
	    h->protocol != IPPROTO_UDP ||
	    ip_is_fragment(h) ||
	    skb->len < ntohs(h->tot_len) + hdr_len + 8 ||
	    ip_fast_csum((char *)h, h->ihl) ||
	    ntohs(h->tot_len) < ntohs(b->udph.len) + sizeof(struct iphdr) ||
	    (tx && b->udph.source != htons(DHCP_SERVER_PORT) &&
	     b->udph.dest != htons(DHCP_CLIENT_PORT)) ||
	    (!tx && b->udph.source != htons(DHCP_CLIENT_PORT) &&
	     b->udph.dest != htons(DHCP_SERVER_PORT)))
		return false;

	return true;
}

static inline bool pt_check_all_ftypes(struct packet_trace *pt,
				       struct sk_buff *skb,
				       bool tx,
				       u8 *id)
{
	int i;

	spin_lock(&pt->match_config_lock);
	for (i = 0; i < MAC80211_PT_MAX_FTYPES; i++) {
		if (pt->ftypes[i].handler &&
		    pt->ftypes[i].enable &&
		    pt->ftypes[i].handler(pt, skb, tx)) {
			*id = pt->ftypes[i].id;
			spin_unlock(&pt->match_config_lock);
			return true;
		}
	}
	spin_unlock(&pt->match_config_lock);

	return false;
}

static void pt_set_mgmt_stype(struct packet_trace *pt, int stype,
			      bool allowed)
{
	stype &= 0x0F;
	if (pt->allowed_mgmt_stypes & BIT(stype)) {
		if (allowed)
			pt->traced_mgmt_stypes |= BIT(stype);
		else
			pt->traced_mgmt_stypes &= ~BIT(stype);
	}
}

static inline int pt_check_mgmt_stype(struct packet_trace *pt,
				      struct sk_buff *skb,
				      u8 *id)
{
	const struct ieee80211_hdr *hdr = (void *)skb->data;
	__le16 fc = hdr->frame_control;
	bool match = false;

	if (ieee80211_is_mgmt(fc)) {
		u16 stype = (le16_to_cpu(fc) & IEEE80211_FCTL_STYPE) >> 4;
		*id = stype & 0x0F;
		spin_lock(&pt->match_config_lock);
		match = BIT(stype & 0x0F) & pt->traced_mgmt_stypes;
		spin_unlock(&pt->match_config_lock);
	}

	return match;
}

static inline bool pt_mac_traceable(struct packet_trace *pt, u8 *addr)
{
	struct sta_def *p, *n;

	spin_lock(&pt->match_station_lock);
	list_for_each_entry_safe(p, n, &pt->station_list, list) {
		if (!p->sta_synced && ether_addr_equal(p->addr, addr)) {
			spin_unlock(&pt->match_station_lock);
			return true;
		}
	}
	spin_unlock(&pt->match_station_lock);

	return false;
}

static inline void pt_set_sta_traceable(struct sta_info *sta, bool set)
{
	struct ieee80211_local *local = sta->local;
	struct packet_trace *pt = local->pt_config;
	struct sta_def *p, *n;

	spin_lock(&pt->match_station_lock);
	list_for_each_entry_safe(p, n, &pt->station_list, list) {
		if (ether_addr_equal(p->addr, sta->addr)) {
			p->sta_synced = set;
			if (set)
				set_sta_flag(sta, WLAN_STA_PACKET_TRACE);
			else
				clear_sta_flag(sta, WLAN_STA_PACKET_TRACE);
			break;
		}
	}
	spin_unlock(&pt->match_station_lock);
}

static inline bool pt_sta_traceable(struct packet_trace *pt,
				    struct sta_info *sta)
{
	return test_sta_flag(sta, WLAN_STA_PACKET_TRACE);
}

static inline u16 pt_get_token(struct packet_trace *pt, bool tx)
{
	u16 token;

	if (tx) {
		pt->tx_token_counter++;

		if (pt->tx_token_counter == 0)
			pt->tx_token_counter++;

		token = pt->tx_token_counter;
	} else {
		pt->rx_token_counter++;

		if (pt->rx_token_counter == 0)
			pt->rx_token_counter++;

		token = pt->rx_token_counter;
	}

	return token;
}

static int ptctrl_show(struct seq_file *seq, void *v)
{
	struct ieee80211_local *local = seq->private;
	struct packet_trace *pt = local->pt_config;
	int i, j;
	struct sta_def *p, *n;

	seq_printf(seq, "Packet trace debug is %s\n",
		   local->pt_enable ? "enabled" : "disabled");

	seq_puts(seq, "Packet trace debug settings\n");

	spin_lock(&pt->match_config_lock);
	seq_printf(seq, "\nPredefined frame types: [%d/%d]\n",
		   pt->num_ftypes, MAC80211_PT_MAX_FTYPES);
	for (i = 0; i < MAC80211_PT_MAX_FTYPES; i++) {
		if (pt->ftypes[i].handler)
			seq_printf(seq, "  %s : %s\n", pt->ftypes[i].name,
				   pt->ftypes[i].enable ?
				   "enabled" : "disabled");
	}

	seq_puts(seq, "\n802.11 MGMT Subtypes:\n");
	for (i = 0; i < MAC80211_PT_MAX_STYPES; i++) {
		if (BIT(i & 0x0F) & pt->traced_mgmt_stypes)
			seq_printf(seq, "  %s\n", pt_mtype_str[i]);
	}

	seq_printf(seq, "\nEther Types: [%d/%d]\n",
		   pt->num_etypes, MAC80211_PT_MAX_ETYPES);
	for (i = 0; i < MAC80211_PT_MAX_ETYPES; i++) {
		if (pt->etypes[i])
			seq_printf(seq, "  0x%04x\n", pt->etypes[i]);
	}
	spin_unlock(&pt->match_config_lock);

	j = 1;
	spin_lock(&pt->match_station_lock);
	seq_printf(seq, "\nStation MAC addresses: [%d]\n", pt->num_stations);
	list_for_each_entry_safe(p, n, &pt->station_list, list) {
		seq_printf(seq, "[%2d] %pM %s%s\n", j++, p->addr,
			   p->persistent ? "(P)" : "",
			   p->sta_synced ? "(S)" : "");
	}
	spin_unlock(&pt->match_station_lock);

	return 0;
}

static int pt_ftype_cmd_handler(struct packet_trace *pt,
				int argc, char **argv, bool add)
{
	int i;

	if (argc < 2)
		return -EINVAL;

	for (i = 0; i < MAC80211_PT_MAX_FTYPES; i++) {
		if (pt->ftypes[i].handler &&
		    !strcmp(argv[1], pt->ftypes[i].name)) {
			spin_lock(&pt->match_config_lock);
			pt->ftypes[i].enable = add;
			spin_unlock(&pt->match_config_lock);

			return PT_CMD_STATUS_HANDLED;
		}
	}

	return PT_CMD_STATUS_NOOP;
}

static int pt_mgmt_cmd_handler(struct packet_trace *pt,
			       int argc, char **argv, bool add)
{
	u32 num;

	if (argc < 3)
		return -EINVAL;

	if (pt_parse_number(argv[2], &num) == -1)
		return -EINVAL;
	if (num >= MAC80211_PT_MAX_STYPES)
		return -EINVAL;

	spin_lock(&pt->match_config_lock);
	pt_set_mgmt_stype(pt, num, add);
	spin_unlock(&pt->match_config_lock);

	return PT_CMD_STATUS_HANDLED;
}

static int pt_ether_cmd_handler(struct packet_trace *pt,
				int argc, char **argv, bool add)
{
	u32 num;
	u8 id;
	int i;

	if (argc < 3)
		return -EINVAL;

	if (pt_parse_number(argv[2], &num) == -1)
		return -EINVAL;
	if (num < ETH_P_802_3_MIN || num > 0xFFFF)
		return -EINVAL;

	spin_lock(&pt->match_config_lock);

	for (i = 0; i < MAC80211_PT_MAX_ETYPES; i++) {
		if (pt->etypes[i] && pt->etypes[i] == num) {
			if (!add) {
				pt->etypes[i] = 0;
				pt->num_etypes--;
				pt_remove_match_type(pt,
						     pt->etypes_id[i]);
			}
			spin_unlock(&pt->match_config_lock);

			return PT_CMD_STATUS_HANDLED;
		}
	}

	if (add) {
		for (i = 0; i < MAC80211_PT_MAX_ETYPES; i++) {
			if (!pt->etypes[i]) {
				if (pt_add_match_type(pt,
						      argv[2], &id)) {
					pt->etypes[i] = num;
					pt->etypes_id[i] = id;
					pt->num_etypes++;
				}
				break;
			}
		}
	}
	spin_unlock(&pt->match_config_lock);

	return PT_CMD_STATUS_HANDLED;
}

static int pt_sta_cmd_handler(struct packet_trace *pt,
			      int argc, char **argv, bool add)
{
	struct ieee80211_local *local = pt->local;
	struct ieee80211_sta *pubsta;
	struct sta_info *sta;
	bool persistent = false;
	u8 mac_addr[ETH_ALEN];
	struct sta_def *p, *n;

	if (argc < 3)
		return -EINVAL;

	if (argv[1][0] == 'p')
		persistent = true;

	if (pt_parse_mac(argv[2], mac_addr) == -1)
		return -EINVAL;

	spin_lock(&pt->match_station_lock);
	list_for_each_entry_safe(p, n, &pt->station_list, list) {
		if (ether_addr_equal(p->addr, mac_addr)) {
			if (add && persistent)
				p->persistent = true;
			if (!add && (persistent || !p->persistent)) {
				list_del(&p->list);
				pt->num_stations--;
				spin_unlock(&pt->match_station_lock);
				kfree(p);
				goto log_sta_op;
			}

			spin_unlock(&pt->match_station_lock);
			return PT_CMD_STATUS_HANDLED;
		}
	}
	spin_unlock(&pt->match_station_lock);

	if (add) {
		p = kzalloc(sizeof(*p), GFP_KERNEL);
		if (!p) {
			spin_unlock(&pt->match_station_lock);
			return -ENOMEM;
		}

		p->persistent = persistent;
		ether_addr_copy(p->addr, mac_addr);
		spin_lock(&pt->match_station_lock);
		list_add_tail(&p->list, &pt->station_list);
		pt->num_stations++;
		spin_unlock(&pt->match_station_lock);
	}

log_sta_op:
	rcu_read_lock();

	pubsta = ieee80211_find_sta_by_ifaddr(&local->hw,
					      mac_addr, NULL);

	if (!pubsta) {
		sta = NULL;
	} else {
		sta = container_of(pubsta, struct sta_info, sta);
		pt_set_sta_traceable(sta, add);
	}

	rcu_read_unlock();

	if (pt->flags & PT_F_LOG_STA_CTL_CMD) {
		PT_LOG_INTERNAL("packet trace: %s%s %pM %s\n",
				sta ? sta->sdata->name : "",
				sta ? " STA" : "MAC",
				mac_addr,
				add ? "added" : "removed");
	}

	return PT_CMD_STATUS_HANDLED;
}

static int pt_all_sta_cmd_handler(struct packet_trace *pt,
				  int argc, char **argv, bool add)
{
	struct ieee80211_local *local = pt->local;
	struct sta_info *sta;
	struct sta_def *p, *n;

	/* only "rem all-sta" */
	if (argc < 2 || add)
		return -EINVAL;

	mutex_lock(&local->sta_mtx);

	list_for_each_entry_rcu(sta, &local->sta_list, list)
		pt_set_sta_traceable(sta, false);

	mutex_unlock(&local->sta_mtx);

	spin_lock(&pt->match_station_lock);

	list_for_each_entry_safe(p, n, &pt->station_list, list) {
		list_del(&p->list);
		spin_unlock(&pt->match_station_lock);
		kfree(p);
		if (pt->flags & PT_F_LOG_STA_CTL_CMD) {
			PT_LOG_INTERNAL("packet trace: MAC %pM removed\n",
					p->addr);
		}
		spin_lock(&pt->match_station_lock);
	}

	spin_unlock(&pt->match_station_lock);
	pt->num_stations = 0;

	return PT_CMD_STATUS_HANDLED;
}

static ssize_t ptctrl_write(struct file *file, const char __user *buf,
			    size_t count, loff_t *ppos)
{
	struct seq_file *seq = file->private_data;
	struct ieee80211_local *local = seq->private;
	struct packet_trace *pt = local->pt_config;
	char data[PT_MAX_INPUT_SZ];
	char *argv[PT_MAX_ARGC];
	int argc;
	int ret;
	bool add = true;

#define CALL_CMDH(cmdh)					\
	do {						\
		ret = pt_##cmdh##_cmd_handler(pt, argc, argv, add);	\
		if (ret == PT_CMD_STATUS_HANDLED)	\
			return count;			\
		if (ret == PT_CMD_STATUS_NOOP)		\
			break;				\
		return ret;				\
	} while (0)

	if (!capable(CAP_NET_ADMIN))
		return -EPERM;

	if (count <= 1)
		return -EINVAL;

	if (count >= sizeof(data))
		count = sizeof(data) - 1;

	if (copy_from_user(data, buf, count))
		return -EFAULT;

	data[count] = '\0';

	argc = pt_parse_args(data, argv, PT_MAX_ARGC);

	if (argc < 2)
		return -EINVAL;

	if (!strcmp(argv[0], "add"))
		add = true;
	else if (!strcmp(argv[0], "rem"))
		add = false;
	else
		return -EINVAL;

	CALL_CMDH(ftype);

	if (!strcmp(argv[1], "mgmt"))
		CALL_CMDH(mgmt);

	if (!strcmp(argv[1], "ether"))
		CALL_CMDH(ether);

	if (!strcmp(argv[1], "sta") || !strcmp(argv[1], "psta"))
		CALL_CMDH(sta);

	if (!strcmp(argv[1], "all-sta"))
		CALL_CMDH(all_sta);

#undef CALL_CMDH

	return -EINVAL;
}

static int ptctrl_open(struct inode *inode, struct file *file)
{
	return single_open(file, ptctrl_show, inode->i_private);
}

static const struct file_operations ptctrl_ops = {
	.owner   = THIS_MODULE,
	.open    = ptctrl_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.write   = ptctrl_write,
	.release = single_release,
};

static void pt_add_debugfs(struct ieee80211_local *local)
{
	struct packet_trace *pt = local->pt_config;
	struct dentry *phyd = local->hw.wiphy->debugfsdir;
	struct dentry *ptd;

	if (!phyd)
		return;

	ptd = debugfs_create_dir("packet_trace", phyd);
	pt->debugfsdir = ptd;

	if (!ptd)
		return;

	debugfs_create_bool("ptenable", S_IWUSR | S_IRUSR, ptd,
			    &local->pt_enable);
	debugfs_create_file("ptctrl",
			    S_IRUGO | S_IWUSR, ptd, local, &ptctrl_ops);
#ifdef CONFIG_MAC80211_PACKET_TRACE_UNIT_TEST
	pt_add_unit_test_debugfs(local, ptd);
#endif
}

static bool pt_sprintf_cookie_info(struct ieee80211_local *local,
				   char *s, size_t max_len,
				   struct packet_trace_cookie *cookie)
{
	struct packet_trace *pt = local->pt_config;
	unsigned long flags;
	struct pt_match_type *match_type;

return false;
	if (cookie->flags & PT_F_TRACE_MGMT) {
		if (pt->traced_mgmt_stypes & BIT(cookie->id & 0x0F))
			snprintf(s, max_len, "MGMT %s",
				 pt_mtype_str[cookie->id & 0x0F]);
		else
			return false;
	} else if (cookie->flags &
		   (PT_F_TRACE_ETHERTYPE | PT_F_TRACE_FRAMETYPE)) {
		spin_lock_irqsave(&pt->match_type_lock, flags);
		match_type = idr_find(&pt->match_types, cookie->id);
		if (match_type)
			snprintf(s, max_len, "%s", match_type->name);
		spin_unlock_irqrestore(&pt->match_type_lock, flags);
		if (!match_type)
			return false;
	} else {
		return false;
	}

	if (pt->flags & PT_F_LOG_PRINT_TOKEN) {
		int len = strlen(s);

		max_len -= len;
		/* print only with enough space, " (5 digits)" + NUL */
		if (max_len >= len + 9) {
			snprintf(s + len, max_len - len,
				 "(%u)", cookie->token);
		}
	}

	return true;
}

#ifdef PT_DEBUG
static void pt_dump_packet(u8 *data, int len)
{
	char s[54]; /* 5 + 3*16 + NUL */
	char *p;
	int slen, offset = 0;

	while (len > 0) {
		slen = min(16, len);
		len -= slen;
		offset += slen;

		p = s;
		sprintf(p, "%04x:", offset);
		p += 5;
		while (slen--) {
			sprintf(p, " %02x", *data++);
			p += 3;
		}

		pr_debug("%s\n", s);
	}
}
#endif

/* Export APIs */

int packet_trace_init(struct ieee80211_local *local)
{
	struct packet_trace *pt;

	local->pt_config = kzalloc(sizeof(*pt), GFP_KERNEL);
	if (!local->pt_config)
		return -ENOMEM;

	pt = local->pt_config;
	pt->local = local;

	idr_init(&pt->match_types);
	spin_lock_init(&pt->match_type_lock);
	spin_lock_init(&pt->match_config_lock);
	spin_lock_init(&pt->match_station_lock);
	INIT_LIST_HEAD(&pt->station_list);

	/* PT_F_LOG_PRINT_SUCCESS is for debug only */
	pt->flags = PT_F_LOG_STA_CTL_CMD |
		PT_F_LOG_WHEN_TAGGED |
		PT_F_LOG_PRINT_TOKEN;

	/* Install handlers for perdefined frame type checks */
	pt_install_ftype_handler(pt, "arp", pt_check_arp, true);
	pt_install_ftype_handler(pt, "dhcp", pt_check_dhcp, true);
	pt_install_ftype_handler(pt, "eapol", pt_check_eapol, false);

	/* Set trace-able MGMT STYPEs */
	pt->allowed_mgmt_stypes = 0x1C0F;
	pt->traced_mgmt_stypes = 0;

	pt_add_debugfs(local);

	if (pt->flags & PT_F_LOG_STA_CTL_CMD) {
		PT_LOG_INTERNAL("packet trace: [%s] initialized\n",
				wiphy_name(local->hw.wiphy));
	}

	return 0;
}
EXPORT_SYMBOL(packet_trace_init);

void packet_trace_exit(struct ieee80211_local *local)
{
	struct packet_trace *pt = local->pt_config;
	struct sta_def *p, *n;

	if (pt) {
		debugfs_remove_recursive(pt->debugfsdir);

		spin_lock(&pt->match_station_lock);
		list_for_each_entry_safe(p, n, &pt->station_list, list)
			list_del(&p->list);
		spin_unlock(&pt->match_station_lock);

		idr_for_each(&pt->match_types, pt_free_match_types, NULL);
		idr_destroy(&pt->match_types);

		kfree(pt);
		local->pt_config = NULL;
	}
}
EXPORT_SYMBOL(packet_trace_exit);

void packet_trace_sta_alloc(struct sta_info *sta)
{
	pt_set_sta_traceable(sta, true);
}
EXPORT_SYMBOL(packet_trace_sta_alloc);

void packet_trace_sta_free(struct sta_info *sta)
{
	pt_set_sta_traceable(sta, false);
}
EXPORT_SYMBOL(packet_trace_sta_free);

void packet_trace_set_tx_info(struct ieee80211_local *local,
			      struct sta_info *sta,
			      struct sk_buff *skb)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);
	struct packet_trace *pt = local->pt_config;
	struct packet_trace_cookie *cookie;
	struct ieee80211_hdr *hdr = (void *)skb->data;
	bool b_sta;
	u8 id;

	info->pt_cookie = 0;

	if (!local->pt_enable || !pt)
		return;

	if (!IS_ERR_OR_NULL(sta))
		b_sta = pt_sta_traceable(pt, sta);
	else
		b_sta = pt_mac_traceable(pt, hdr->addr1);

	if (b_sta) {
		cookie = (struct packet_trace_cookie *)
			&info->pt_cookie;

		if (pt_check_mgmt_stype(pt, skb, &id))
			cookie->flags = PT_F_TRACE_MGMT;
		else if (pt_check_all_etypes(pt, skb, &id))
			cookie->flags = PT_F_TRACE_ETHERTYPE;
		else if (pt_check_all_ftypes(pt, skb, true, &id))
			cookie->flags = PT_F_TRACE_FRAMETYPE;

		if (cookie->flags) {
			cookie->id = id;
			cookie->token = pt_get_token(pt, true);

			if (pt->flags & PT_F_LOG_WHEN_TAGGED) {
				if (!IS_ERR_OR_NULL(sta))
					PT_LOG_INTERNAL(
						"%s: STA %pM TX traced\n",
						sta->sdata->name,
						sta->addr);
				else
					PT_LOG_INTERNAL(
						"%s: STA %pM TX traced\n",
						wiphy_name(local->hw.wiphy),
						hdr->addr1);
#ifdef PT_DEBUG
				pt_dump_packet(skb->data, min(48, skb->len));
#endif
			}
		}
	}
}
EXPORT_SYMBOL(packet_trace_set_tx_info);

void packet_trace_set_rx_status(struct ieee80211_local *local,
				struct sta_info *sta,
				struct sk_buff *skb)
{
	struct ieee80211_rx_status *status = IEEE80211_SKB_RXCB(skb);
	struct packet_trace *pt = local->pt_config;
	struct packet_trace_cookie *cookie;
	struct ieee80211_hdr *hdr = (void *)skb->data;
	bool b_sta;
	u8 id;

	status->pt_cookie = 0;

	if (!local->pt_enable || !pt)
		return;

	if (!IS_ERR_OR_NULL(sta))
		b_sta = pt_sta_traceable(pt, sta);
	else
		b_sta = pt_mac_traceable(pt, hdr->addr2);

	if (b_sta) {
		cookie = (struct packet_trace_cookie *)&status->pt_cookie;

		if (pt_check_mgmt_stype(pt, skb, &id))
			cookie->flags = PT_F_TRACE_MGMT;
		else if (pt_check_all_etypes(pt, skb, &id))
			cookie->flags = PT_F_TRACE_ETHERTYPE;
		else if (pt_check_all_ftypes(pt, skb, false, &id))
			cookie->flags = PT_F_TRACE_FRAMETYPE;

		if (cookie->flags) {
			cookie->id = id;
			cookie->token = pt_get_token(pt, false);

			if (pt->flags & PT_F_LOG_WHEN_TAGGED) {
				if (!IS_ERR_OR_NULL(sta))
					PT_LOG_INTERNAL(
						"%s: STA %pM RX traced\n",
						sta->sdata->name,
						sta->addr);
				else
					PT_LOG_INTERNAL(
						"%s: STA %pM RX traced\n",
						wiphy_name(local->hw.wiphy),
						hdr->addr2);
#ifdef PT_DEBUG
				pt_dump_packet(skb->data, min(48, skb->len));
#endif
			}
		}
	}
}
EXPORT_SYMBOL(packet_trace_set_rx_status);

inline bool packet_trace_tx_skb_traced(struct sk_buff *skb)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);
	struct packet_trace_cookie *cookie;

	cookie = (struct packet_trace_cookie *)&info->pt_cookie;

	return cookie->flags & PT_F_TRACE;
}
EXPORT_SYMBOL(packet_trace_tx_skb_traced);

inline bool packet_trace_rx_status_traced(struct sk_buff *skb)
{
	struct ieee80211_rx_status *status = IEEE80211_SKB_RXCB(skb);
	struct packet_trace_cookie *cookie;

	cookie = (struct packet_trace_cookie *)&status->pt_cookie;

	return cookie->flags & PT_F_TRACE;
}
EXPORT_SYMBOL(packet_trace_rx_status_traced);

void packet_trace_tx_log_dbg(struct ieee80211_local *local,
			     struct sk_buff *skb,
			     ieee80211_tx_result result,
			     const char *driver,
			     const char *fmt, ...)
{
	struct packet_trace *pt = local->pt_config;
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);
	struct packet_trace_cookie *cookie;
	struct ieee80211_hdr *hdr;
	char cookie_str[PT_LOG_COOKIE_STR_MAX_SZ];
	char prefix[PT_LOG_PREFIX_STR_MAX_SZ];
	u8 *ra;
	u16 sn;
	struct va_format vaf = {
		.fmt = fmt,
	};
	va_list args;

	if (!local->pt_enable || !pt)
		return;

	cookie = (struct packet_trace_cookie *)&info->pt_cookie;
	if (!(cookie->flags & PT_F_TRACE))
		return;

	if (!pt_sprintf_cookie_info(local, cookie_str,
				    PT_LOG_COOKIE_STR_MAX_SZ, cookie))
		return;

	hdr = (void *)skb->data;
	ra = hdr->addr1;
	sn = (__le16_to_cpu(hdr->seq_ctrl) & IEEE80211_SCTL_SEQ) >> 4;
	if (result != TX_DROP) {
		if (!(pt->flags & PT_F_LOG_PRINT_SUCCESS))
			return;
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM TX SN=%u: %s - %s",
			driver, ra, sn, cookie_str,
			(result == TX_CONTINUE) ? "CONTINUE" : "QUEUED");
	} else {
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM TX SN=%u: %s - DROP!",
			driver, ra, sn, cookie_str);
	}

	va_start(args, fmt);
	vaf.va = &args;
	pr_debug("%s: %pV\n", prefix, &vaf);
	va_end(args);
}
EXPORT_SYMBOL(packet_trace_tx_log_dbg);

void packet_trace_tx_status_log_dbg(struct ieee80211_local *local,
				    struct sk_buff *skb,
				    const char *driver,
				    const char *fmt, ...)
{
	struct packet_trace *pt = local->pt_config;
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);
	struct packet_trace_cookie *cookie;
	struct ieee80211_hdr *hdr;
	char cookie_str[PT_LOG_COOKIE_STR_MAX_SZ];
	char prefix[PT_LOG_PREFIX_STR_MAX_SZ];
	bool tx_success;
	/*bool tx_no_ack;*/
	u8 *ra;
	u16 sn;
	struct va_format vaf = {
		.fmt = fmt,
	};
	va_list args;

	if (!local->pt_enable || !pt)
		return;

	cookie = (struct packet_trace_cookie *)&info->pt_cookie;
	if (!(cookie->flags & PT_F_TRACE))
		return;

	if (!pt_sprintf_cookie_info(local, cookie_str,
				    PT_LOG_COOKIE_STR_MAX_SZ, cookie))
		return;

	tx_success = info->flags & IEEE80211_TX_STAT_NOACK_TRANSMITTED ||
		info->flags & IEEE80211_TX_STAT_ACK;

	hdr = (void *)skb->data;
	ra = hdr->addr1;
	sn = (__le16_to_cpu(hdr->seq_ctrl) & IEEE80211_SCTL_SEQ) >> 4;
	if (tx_success) {
		if (!(pt->flags & PT_F_LOG_PRINT_SUCCESS))
			return;
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM TX SN=%u: %s - SENT",
			 driver, ra, sn, cookie_str);
	} else {
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM TX SN=%u: %s - FAIL",
			 driver, ra, sn, cookie_str);
	}

	va_start(args, fmt);
	vaf.va = &args;
	pr_debug("%s: %pV\n", prefix, &vaf);
	va_end(args);
}
EXPORT_SYMBOL(packet_trace_tx_status_log_dbg);

void packet_trace_rx_status_log_dbg(struct ieee80211_local *local,
				    struct sk_buff *skb,
				    ieee80211_rx_result result,
				    const char *driver,
				    const char *fmt, ...)
{
	struct packet_trace *pt = local->pt_config;
	struct ieee80211_rx_status *status = IEEE80211_SKB_RXCB(skb);
	struct packet_trace_cookie *cookie;
	struct ieee80211_hdr *hdr;
	char cookie_str[PT_LOG_COOKIE_STR_MAX_SZ];
	char prefix[PT_LOG_PREFIX_STR_MAX_SZ];
	u8 *ta;
	u16 sn;
	struct va_format vaf = {
		.fmt = fmt,
	};
	va_list args;

	if (!local->pt_enable || !pt)
		return;

	cookie = (struct packet_trace_cookie *)&status->pt_cookie;
	if (!(cookie->flags & PT_F_TRACE))
		return;

	if (!pt_sprintf_cookie_info(local, cookie_str,
				    PT_LOG_COOKIE_STR_MAX_SZ, cookie))
		return;

	hdr = (void *)skb->data;
	ta = hdr->addr2;
	sn = (__le16_to_cpu(hdr->seq_ctrl) & IEEE80211_SCTL_SEQ) >> 4;
	if (result == RX_CONTINUE || result == RX_QUEUED) {
		if (!(pt->flags & PT_F_LOG_PRINT_SUCCESS))
			return;
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM RX RSSI=%d SN=%u: %s - %s",
			 driver, ta, status->signal, sn, cookie_str,
			(result == RX_CONTINUE) ? "CONTINUE" : "QUEUED");
	} else {
		snprintf(prefix, PT_LOG_PREFIX_STR_MAX_SZ,
			 "%s: STA %pM RX RSSI=%d SN=%u: %s - DROP",
			 driver, ta, status->signal, sn, cookie_str);
	}

	va_start(args, fmt);
	vaf.va = &args;
	pr_debug("%s: %pV\n", prefix, &vaf);
	va_end(args);
}
EXPORT_SYMBOL(packet_trace_rx_status_log_dbg);

/* Utility functions */

static int pt_parse_dec_num(char *str, u32 *num)
{
	char c;

	*num = 0;
	if (*str == '\0')
		return -1;

	while ((c = *str++)) {
		if (c < '0' || c > '9')
			return -1;
		c -= '0';

		if (*num > UINT_MAX / 10)
			return -1;
		if (*num == UINT_MAX / 10 && c > UINT_MAX % 10)
			return -1;

		*num *= 10;
		*num += c;
	}

	return 0;
}

static int pt_parse_hex_num(char *str, u32 *num)
{
	char c;
	int val;

	*num = 0;
	if (*str == '\0')
		return -1;

	while ((c = *str++)) {
		val = hex_to_bin(c);
		if (val == -1)
			return -1;

		if (*num > UINT_MAX >> 4)
			return -1;

		*num <<= 4;
		*num += val;
	}

	return 0;
}

int pt_parse_number(char *str, u32 *num)
{
	if (*str == '0' && tolower(*(str + 1)) == 'x')
		return pt_parse_hex_num(str + 2, num);
	else
		return pt_parse_dec_num(str, num);
}

int pt_parse_mac(char *str, u8 *addr)
{
	char c;
	int i = 0;
	int val_h, val_l;

	eth_zero_addr(addr);
	while (*str && i < ETH_ALEN) {
		c = *str++;
		val_h = 0;
		val_l = hex_to_bin(c);
		if (val_l == -1)
			return -1;

		if (*str != '\0' && *str != ':') {
			c = *str++;
			val_h = val_l << 4;
			val_l = hex_to_bin(c);
			if (val_l == -1)
				return -1;
		}

		if (*str != '\0' && *str != ':')
			return -1;
		str++;

		addr[i++] = val_h + val_l;
	}

	return i;
}

int pt_parse_args(char *str, char **argv, int max_argc)
{
	int argc = 0;
	char c;

	while (argc < max_argc) {
		while ((c = *str)) {
			if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
				break;
			str++;
		}

		if (*str == '\0')
			break;

		argv[argc++] = str;

		while ((c = *str)) {
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
				break;
			str++;
		}

		*str = '\0';
		str++;
	}

	return argc;
}

