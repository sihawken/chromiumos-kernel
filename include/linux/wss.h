/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_WSS_H
#define _LINUX_WSS_H

#include <linux/types.h>
#include <linux/mutex.h>

struct node;
struct lruvec;
struct mem_cgroup;
struct pglist_data;
struct scan_control;
struct lru_gen_mm_walk;

#define ANON_AND_FILE 2

#define MIN_NR_BINS 4
#define MAX_NR_BINS 16

struct wss_bin {
	unsigned long idle_age;
	unsigned long nr_pages[ANON_AND_FILE];
};

struct wss {
	/* protects bins */
	struct mutex bins_lock;
	/* protects reaccess_bins */
	struct mutex reaccess_bins_lock;
	struct kernfs_node *notifier;
	unsigned long timestamp;
	unsigned long report_threshold;
	unsigned long refresh_threshold;
	struct wss_bin bins[MAX_NR_BINS];
	struct wss_bin reaccess_bins[MAX_NR_BINS];
};

void wss_register_node(struct node *node);
void wss_unregister_node(struct node *node);

void wss_init(struct wss *wss);
void wss_destroy(struct wss *wss);
struct wss *lruvec_wss(struct lruvec *lruvec);

ssize_t wss_intervals_ms_parse(char *src, struct wss_bin *bins);

/*
 * wss->bins needs to be locked
 * refreshes wss based on the refresh threshold
 */
void wss_refresh(struct wss *wss, struct mem_cgroup *root,
		 struct pglist_data *pgdat);
void report_reaccess(struct lruvec *lruvec, struct lru_gen_mm_walk *walk);
void report_wss(struct pglist_data *pgdat, struct scan_control *sc);

#endif /* _LINUX_WSS_H */
