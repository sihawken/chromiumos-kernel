/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_PART_STAT_H
#define _LINUX_PART_STAT_H

#include <linux/genhd.h>
#include <asm/local.h>

#define RECORD_IO_SIZE_DISTRIBUTION

#ifdef RECORD_IO_SIZE_DISTRIBUTION

#define IO_SIZE_DIST_SHIFT_BASE 9
#define IO_SIZE_DIST_SHIFT_MAX 20
#define IO_SIZE_DIST_BUCKET_COUNT (IO_SIZE_DIST_SHIFT_MAX - IO_SIZE_DIST_SHIFT_BASE + 1)

#define IO_SIZE_DIST_PRINT_PATTERN \
	"%8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu %8lu\n"
#define IO_SIZE_DIST_PRINT_VALS(d) \
	 d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11]
#define IO_SIZE_DIST_PRINT_FORMAT(s) \
	IO_SIZE_DIST_PRINT_PATTERN IO_SIZE_DIST_PRINT_PATTERN \
	IO_SIZE_DIST_PRINT_PATTERN IO_SIZE_DIST_PRINT_PATTERN, \
	IO_SIZE_DIST_PRINT_VALS(s.in_size_dist[STAT_READ].buckets), \
	IO_SIZE_DIST_PRINT_VALS(s.out_size_dist[STAT_READ].buckets), \
	IO_SIZE_DIST_PRINT_VALS(s.in_size_dist[STAT_WRITE].buckets), \
	IO_SIZE_DIST_PRINT_VALS(s.out_size_dist[STAT_WRITE].buckets)

static inline unsigned int io_size_to_dist_bucket(unsigned int bytes)
{
	if (bytes <= (1 << IO_SIZE_DIST_SHIFT_BASE))
		return 0;

	return min(IO_SIZE_DIST_SHIFT_MAX, order_base_2(bytes)) - IO_SIZE_DIST_SHIFT_BASE;
}

/*
 * Bucket number of requests per size. Sizes are to be rounded tro the nearest
 * higher power of two (starting from 512-bytes up to 1MiB).
 */
struct io_size_distribution {
unsigned long buckets[IO_SIZE_DIST_BUCKET_COUNT];
};

#endif  // RECORD_IO_SIZE_DISTRIBUTION

struct disk_stats {
	u64 nsecs[NR_STAT_GROUPS];
	unsigned long sectors[NR_STAT_GROUPS];
	unsigned long ios[NR_STAT_GROUPS];
	unsigned long merges[NR_STAT_GROUPS];
#ifdef RECORD_IO_SIZE_DISTRIBUTION
	struct io_size_distribution in_size_dist[NR_STAT_GROUPS];
	struct io_size_distribution out_size_dist[NR_STAT_GROUPS];
#endif  // RECORD_IO_SIZE_DISTRIBUTION
	unsigned long io_ticks;
	local_t in_flight[2];
};

/*
 * Macros to operate on percpu disk statistics:
 *
 * {disk|part|all}_stat_{add|sub|inc|dec}() modify the stat counters and should
 * be called between disk_stat_lock() and disk_stat_unlock().
 *
 * part_stat_read() can be called at any time.
 */
#define part_stat_lock()	preempt_disable()
#define part_stat_unlock()	preempt_enable()

#define part_stat_get_cpu(part, field, cpu)				\
	(per_cpu_ptr((part)->bd_stats, (cpu))->field)

#define part_stat_get(part, field)					\
	part_stat_get_cpu(part, field, smp_processor_id())

#define part_stat_read(part, field)					\
({									\
	typeof((part)->bd_stats->field) res = 0;			\
	unsigned int _cpu;						\
	for_each_possible_cpu(_cpu)					\
		res += per_cpu_ptr((part)->bd_stats, _cpu)->field; \
	res;								\
})

static inline void part_stat_set_all(struct block_device *part, int value)
{
	int i;

	for_each_possible_cpu(i)
		memset(per_cpu_ptr(part->bd_stats, i), value,
				sizeof(struct disk_stats));
}

#define part_stat_read_accum(part, field)				\
	(part_stat_read(part, field[STAT_READ]) +			\
	 part_stat_read(part, field[STAT_WRITE]) +			\
	 part_stat_read(part, field[STAT_DISCARD]))

#define __part_stat_add(part, field, addnd)				\
	__this_cpu_add((part)->bd_stats->field, addnd)

#define part_stat_add(part, field, addnd)	do {			\
	__part_stat_add((part), field, addnd);				\
	if ((part)->bd_partno)						\
		__part_stat_add(bdev_whole(part), field, addnd);	\
} while (0)

#define part_stat_dec(part, field)					\
	part_stat_add(part, field, -1)
#define part_stat_inc(part, field)					\
	part_stat_add(part, field, 1)
#define part_stat_sub(part, field, subnd)				\
	part_stat_add(part, field, -subnd)

#define part_stat_local_dec(part, field)				\
	local_dec(&(part_stat_get(part, field)))
#define part_stat_local_inc(part, field)				\
	local_inc(&(part_stat_get(part, field)))
#define part_stat_local_read(part, field)				\
	local_read(&(part_stat_get(part, field)))
#define part_stat_local_read_cpu(part, field, cpu)			\
	local_read(&(part_stat_get_cpu(part, field, cpu)))

#endif /* _LINUX_PART_STAT_H */
