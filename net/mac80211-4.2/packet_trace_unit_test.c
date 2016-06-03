/* Copyright */
#include <linux/kernel.h>
#include <linux/ctype.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/etherdevice.h>
#include <linux/bitops.h>
#include <linux/export.h>
#include <linux/debugfs.h>
#include <net/cfg80211.h>
#include <net/mac80211.h>

#include "packet_trace_util_i.h"

struct parse_string_test_vector {
	char *input;
	int argc;
	char *argv[PT_MAX_ARGC];
};

struct parse_number_test_vector {
	char *input;
	int ret;
	u32 value;
};

struct parse_mac_test_vector {
	char *input;
	int ret;
	u8 mac[ETH_ALEN];
};

static struct parse_string_test_vector test_strings[] = {
	{
		"add arp",
		2,
		{
			"add", "arp"
		}
	},
	{
		" \tadd\t\r\narp",
		2,
		{
			"add", "arp"
		}
	},
	{
		"1 2 3 4 5 6",
		5, /* PT_MAX_ARGC */
		{
			"1", "2", "3", "4", "5"
		}
	},
	{
		"   \t\r\n",
		0,
	},
	{
		NULL,
	}
};

static struct parse_number_test_vector test_numbers[] = {
	{ "0x0f", 0, 15 },
	{ "16", 0, 16 },
	{ "15abc", -1, 0 },
	{ "0x15abc", 0, 0x15abc },
	{ "-5", -1, 0 },
	{ "4294967295", 0, 4294967295u },
	{ "4294967296", -1, 0 },
	{ "0xFFFFFFFF", 0, 0xffffffffu },
	{ "0x100000000", -1, 0 },
	{ NULL, }
};

static struct parse_mac_test_vector test_macs[] = {
	{ "11:22:33:44:55:66", 6, { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 } },
	{ "99-22-33-44-55-66", -1, },
	{ "a:bc:de:0f:12:34", 6, { 0xa, 0xbc, 0xde, 0xf, 0x12, 0x34 } },
	{ "77:88:ab:cd:ef:gh", -1, },
	{ NULL, }
};

static int pttest_show(struct seq_file *seq, void *v)
{
	char data[PT_MAX_INPUT_SZ];
	char *argv[PT_MAX_ARGC];
	int argc;
	int i, j, ret;
	u32 value;
	u8 mac[ETH_ALEN];
	bool pass;

	seq_puts(seq, "Test parsing into argc and argv...\n");
	i = 0;
	while (test_strings[i].input) {
		pass = false;
		strncpy(data, test_strings[i].input, PT_MAX_INPUT_SZ);
		argc = pt_parse_args(data, argv, PT_MAX_ARGC);
		if (argc == test_strings[i].argc) {
			for (j = 0; j < argc; j++) {
				if (strcmp(argv[j], test_strings[i].argv[j]))
					break;
			}
			if (j == argc)
				pass = true;
		}
		seq_printf(seq, "%s: \"%s\" -> %d:", pass ? "PASS" : "FAIL",
			   test_strings[i].input, argc);
		for (j = 0; j < argc; j++)
			seq_printf(seq, " %s", argv[j]);
		seq_puts(seq, "\n");
		i++;
	}

	seq_puts(seq, "Test parsing numbers...\n");
	i = 0;
	while (test_numbers[i].input) {
		pass = false;
		strncpy(data, test_numbers[i].input, PT_MAX_INPUT_SZ);
		ret = pt_parse_number(data, &value);
		if (ret == test_numbers[i].ret &&
		    (ret == -1 || value == test_numbers[i].value))
			pass = true;
		seq_printf(seq, "%s: \"%s\" -> %d, %u (0x%x)\n",
			   pass ? "PASS" : "FAIL",
			   test_numbers[i].input, ret, value, value);
		i++;
	}

	seq_puts(seq, "Test MAC addresses...\n");
	i = 0;
	while (test_macs[i].input) {
		pass = false;
		strncpy(data, test_macs[i].input, PT_MAX_INPUT_SZ);
		ret = pt_parse_mac(data, mac);
		if (ret == test_macs[i].ret &&
		    (ret == -1 || ether_addr_equal(mac, test_macs[i].mac)))
			pass = true;
		seq_printf(seq, "%s: \"%s\" -> %d, ", pass ? "PASS" : "FAIL",
			   test_macs[i].input, ret);
		seq_printf(seq, "%02x:%02x:%02x:%02x:%02x:%02x\n",
			   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
		i++;
	}

	return 0;
}

static int pttest_open(struct inode *inode, struct file *file)
{
	return single_open(file, pttest_show, inode->i_private);
}

static const struct file_operations pttest_ops = {
	.owner   = THIS_MODULE,
	.open    = pttest_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.write   = NULL,
	.release = single_release,
};

void pt_add_unit_test_debugfs(struct ieee80211_local *local,
			      struct dentry *ptd)
{
	debugfs_create_file("pttest",
			    S_IRUGO, ptd, local, &pttest_ops);
}

