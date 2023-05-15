// SPDX-License-Identifier: GPL-2.0

#include <linux/wss.h>
#include <linux/mmzone.h>

/* For now just embed wss in the lruvec.
 * Consider only allocating struct wss when it's used
 * since sizeof(struct wss) is ~864 bytes.
 */
struct wss *lruvec_wss(struct lruvec *lruvec)
{
	return &lruvec->__wss;
}

void wss_init(struct wss *wss)
{
	mutex_init(&wss->bins_lock);
	mutex_init(&wss->reaccess_bins_lock);
	wss->bins[0].idle_age = -1;
	wss->notifier = NULL;
	wss->reaccess_bins[0].idle_age = -1;
}

void wss_destroy(struct wss *wss)
{
	mutex_destroy(&wss->bins_lock);
	mutex_destroy(&wss->reaccess_bins_lock);
	memset(wss, 0, sizeof(*wss));
}

ssize_t wss_intervals_ms_parse(char *src, struct wss_bin *bins)
{
	int err, i = 0;
	char *cur, *next = strim(src);

	while ((cur = strsep(&next, ","))) {
		unsigned int msecs;

		err = kstrtouint(cur, 0, &msecs);
		if (err)
			return err;

		bins[i].idle_age = msecs_to_jiffies(msecs);
		if (i > 0 && bins[i].idle_age <= bins[i - 1].idle_age)
			return -EINVAL;

		if (++i == MAX_NR_BINS)
			return -ERANGE;
	}

	if (i && i < MIN_NR_BINS - 1)
		return -ERANGE;

	bins[i].idle_age = -1;
	return 0;
}
