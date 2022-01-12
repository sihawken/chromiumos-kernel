#include <linux/ring_buffer.h>
#include <generated/utsrelease.h>
#include <linux/stacktrace.h>
#include <linux/writeback.h>
#include <linux/kallsyms.h>
#include <linux/security.h>
#include <linux/seq_file.h>
#include <linux/notifier.h>
#include <linux/irqflags.h>
#include <linux/debugfs.h>
#include <linux/tracefs.h>
#include <linux/pagemap.h>
#include <linux/hardirq.h>
#include <linux/linkage.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/ftrace.h>
#include <linux/module.h>
#include <linux/percpu.h>
#include <linux/splice.h>
#include <linux/kdebug.h>
#include <linux/string.h>
#include <linux/mount.h>
#include <linux/rwsem.h>
#include <linux/slab.h>
#include <linux/ctype.h>
#include <linux/init.h>
#include <linux/poll.h>
#include <linux/nmi.h>
#include <linux/fs.h>
#include <linux/trace.h>
#include <linux/sched/clock.h>
#include <linux/sched/rt.h>
#include <linux/sched/mm.h>
#include <linux/syscalls.h>

int arc_tracing_is_on(void);
void arc_tracing_on(void);
void arc_tracing_off(void);
void arc_tracing_reset(void);

#define ARC_TRACE_READ 1
#define ARC_TRACE_WRITE 2
#define ARC_TRACE_PG_FAULT 3
#define ARC_TRACE_OPEN 4
#define ARC_TRACE_ADVISE 5

static DEFINE_SPINLOCK(atrace_pid_spinlock);
static DEFINE_SPINLOCK(atrace_string_spinlock);
static DEFINE_SPINLOCK(atrace_stat_spinlock);

static ssize_t
arc_tracing_on_read(struct file *filp, char __user *ubuf,
	       size_t cnt, loff_t *ppos)
{
	char buf[64];
	int r;

	r = arc_tracing_is_on();
	r = sprintf(buf, "%d\n", r);

	return simple_read_from_buffer(ubuf, cnt, ppos, buf, r);
}

static ssize_t
arc_tracing_on_write(struct file *filp, const char __user *ubuf,
		size_t cnt, loff_t *ppos) {
	unsigned long val;
	int ret;

	ret = kstrtoul_from_user(ubuf, cnt, 10, &val);
	if (ret)
		return ret;

	if (val) {
		arc_tracing_on();
	} else {
		arc_tracing_off();
	}

	(*ppos)++;

	return cnt;
}

static int arc_tracing_on_open(struct inode *inode, struct file *filp) {
	return 0;
}

static int arc_tracing_on_release(struct inode *inode, struct file *file) {
	return 0;
}

const struct file_operations rb_arc_on_fops = {
	.open		= arc_tracing_on_open,
	.read		= arc_tracing_on_read,
	.write		= arc_tracing_on_write,
	.release	= arc_tracing_on_release,
	.llseek		= default_llseek,
};

static void* arc_t_start(struct seq_file *m, loff_t *pos);
static void* arc_t_next(struct seq_file *m, void *v, loff_t *pos);
static void arc_t_stop(struct seq_file *m, void *p);
static int arc_t_show(struct seq_file *m, void *v);

static const struct seq_operations show_arc_traces_seq_ops = {
	.start		= arc_t_start,
	.next		= arc_t_next,
	.stop		= arc_t_stop,
	.show		= arc_t_show,
};

static int arc_tracing_read_open(struct inode *inode, struct file *file) {
	return seq_open(file, &show_arc_traces_seq_ops);
}

static int arc_tracing_read_release(struct inode *inode, struct file *file) {
	return 0;
}

const struct file_operations rb_arc_read_fops = {
	.open		= arc_tracing_read_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= arc_tracing_read_release,
};
//----------------------------------------------------------------------------//
pid_t __getpid(void) {
  if (!current)
    return 0;
  return task_tgid_vnr(current);
}
//----------------------------------------------------------------------------//
#define DEBUG_INFO 1
//----------------------------------------------------------------------------//
#define MAX_PID_NAME 	48
#define PID_CAPACITY 	2000

struct PidDescriptor {
	unsigned int	in_use;
	unsigned int	pid;
	unsigned int 	name_valid;
	char			name[MAX_PID_NAME];
};

struct PidDescriptor __pid_descriptors[PID_CAPACITY] = {0};

#if DEBUG_INFO
unsigned int __max_pid_descriptor_search = 0;
unsigned int __total_pid_descriptors = 0;
#endif

static unsigned int __get_int_hint(unsigned int v, unsigned int capacity) {
	v = ((v >> 16) ^ v) * 0x45d9f3b;
	v = ((v >> 16) ^ v) * 0x45d9f3b;
	v = (v >> 16) ^ v;
	return (v % capacity);
}

static unsigned int __get_string_hint(const char* ptr, int max, unsigned int capacity) {
    int p = 16777619;
    int hash = (int)2166136261;

	int i;
    for (i = 0; i < max; ++i) {
    	unsigned char b = ptr[i];
    	if (!b)
    		break;
        hash = (hash ^ b) * p;
    }

    hash += hash << 13;
    hash ^= hash >> 7;
    hash += hash << 3;
    hash ^= hash >> 17;
    hash += hash << 5;

    return hash % capacity;
}


static void refresh_pid_descriptor_name(unsigned int pid_descriptor) {
	if (__pid_descriptors[pid_descriptor].name_valid)
		return;
	if (current)
		get_cmdline(current, __pid_descriptors[pid_descriptor].name, MAX_PID_NAME - 1);
	__pid_descriptors[pid_descriptor].name[MAX_PID_NAME - 1] = 0;
	__pid_descriptors[pid_descriptor].name_valid =
			current != NULL && strncmp(__pid_descriptors[pid_descriptor].name, "zygote", 6);
}

static unsigned int __allocate_pid_descriptor(pid_t pid, unsigned int hint) {
	unsigned int i;
	spin_lock(&atrace_pid_spinlock);
	for (i = 0; i < PID_CAPACITY; ++i) {
		  if (__pid_descriptors[hint].pid == pid)
			  break;
		  if (!__pid_descriptors[hint].in_use) {
			  __pid_descriptors[hint].in_use = 1;
			  __pid_descriptors[hint].pid = pid;
#if DEBUG_INFO
			  if (!(__total_pid_descriptors++ % 25)) {
				  printk("## INFO: pid descriptor table usage: %d %d%c\n",
						  __total_pid_descriptors,
						  (__total_pid_descriptors * 100)/PID_CAPACITY,
						  '%');
			  }
#endif
			  break;
		  }
		  hint = (hint + 1) % PID_CAPACITY;
	}
	spin_unlock(&atrace_pid_spinlock);

	if (i >= PID_CAPACITY) {
	  printk("## FATAL: failed to allocate pid descriptor: %d\n", pid);
	  return 0;
	}

	refresh_pid_descriptor_name(hint);

	return hint;
}

static unsigned int __get_pid_hint(pid_t pid) {
	return __get_int_hint(pid, PID_CAPACITY);
}

static unsigned int __get_pid_descriptor(void) {
	pid_t pid = __getpid();
	unsigned int hint = __get_pid_hint(pid);
	unsigned int i;

	for (i = 0; i < PID_CAPACITY; ++i) {
		if (!__pid_descriptors[hint].in_use)
			return __allocate_pid_descriptor(pid, hint);
		if (__pid_descriptors[hint].pid == pid) {
#if DEBUG_INFO
			if (i >=__max_pid_descriptor_search) {
				__max_pid_descriptor_search = i + 1;
				printk("## INFO: max pid descriptor search: %d\n", __max_pid_descriptor_search);
			}
#endif
			return hint;
		}
		hint = (hint + 1) % PID_CAPACITY;
	}

	printk("## FATAL: failed to resolve pid descriptor: %d\n", pid);
	return 0;
}
//----------------------------------------------------------------------------//
#define MAX_STRING_DESCRIPTOR_DATA 	128
#define STRING_DESCRIPTOR_CAPACITY 	30000

struct StringDescriptor {
	unsigned int	in_use;
	char			data[MAX_STRING_DESCRIPTOR_DATA];
};

struct StringDescriptor __string_descriptors[STRING_DESCRIPTOR_CAPACITY] = {0};

#if DEBUG_INFO
unsigned int __max_string_descriptor_search = 0;
unsigned int __total_string_descriptors = 0;
#endif

static unsigned int __allocate_string_descriptor(const char* data, unsigned int hint) {
	unsigned int i;
	spin_lock(&atrace_string_spinlock);
	for (i = 0; i < STRING_DESCRIPTOR_CAPACITY; ++i) {
		  if (!strncmp(__string_descriptors[hint].data, data, MAX_STRING_DESCRIPTOR_DATA))
			  break;
		  if (!__string_descriptors[hint].in_use) {
			  __string_descriptors[hint].in_use = 1;
			  strncpy(__string_descriptors[hint].data, data, MAX_STRING_DESCRIPTOR_DATA);
			  __string_descriptors[hint].data[MAX_STRING_DESCRIPTOR_DATA - 1] = 0;
#if DEBUG_INFO
			  if (!(++__total_string_descriptors % 100)) {
				  printk("## INFO: string descriptor table usage: %d %d%c\n",
						  __total_string_descriptors,
						  (__total_string_descriptors * 100) / STRING_DESCRIPTOR_CAPACITY,
						  '%');
			  }
#endif
			  break;
		  }
		  hint = (hint + 1) % STRING_DESCRIPTOR_CAPACITY;
	}
	spin_unlock(&atrace_string_spinlock);

	if (i >= STRING_DESCRIPTOR_CAPACITY) {
		printk("## FATAL: failed to allocate string descriptor: %s\n", data);
		return 0;
	}

	return hint;
}

static unsigned int __get_string_descriptor(const char* data) {
	unsigned int hint;
	unsigned int i;

	hint = __get_string_hint(data, MAX_STRING_DESCRIPTOR_DATA, STRING_DESCRIPTOR_CAPACITY);

	for (i = 0; i < STRING_DESCRIPTOR_CAPACITY; ++i) {
	  if (!__string_descriptors[hint].in_use)
		  return __allocate_string_descriptor(data, hint);

	  if (!strncmp(__string_descriptors[hint].data, data, MAX_STRING_DESCRIPTOR_DATA)) {
#if DEBUG_INFO
			if (i >=__max_string_descriptor_search) {
				__max_string_descriptor_search = i + 1;
				printk("## INFO: max string descriptor search: %d\n", __max_string_descriptor_search);
			}
#endif
			return hint;
	  }

	  hint = (hint + 1) % STRING_DESCRIPTOR_CAPACITY;
  }

  printk("## FATAL: failed to resolve string descriptor: %s\n", data);
  return 0;
}

//----------------------------------------------------------------------------//
static unsigned int __get_fs_descriptor(struct file* file) {
/*
  const char* mount_point;
  char buffer[256];
  char buffer_mnt[256];

  if (!file)
    return __get_string_descriptor("raw_memory");
 
  if (file->f_path.mnt) {
    mount_point = dentry_path_raw(file->f_path.mnt->mnt_root, buffer_mnt, sizeof(buffer_mnt));
  } else {
    mount_point = "no_mount";
  }
    
  sprintf(buffer, "%s(%s)", file->f_inode->i_sb->s_type->name, mount_point);
  return __get_string_descriptor(buffer);*/
  char buffer[256];

  if (!file)
    return __get_string_descriptor("raw_memory");
  
  if (file->f_op->hint_name) {
    sprintf(buffer, "%s(%s)", file->f_inode->i_sb->s_type->name, file->f_op->hint_name);
  } else {
    sprintf(buffer, "%s", file->f_inode->i_sb->s_type->name);
  }
  
  return __get_string_descriptor(buffer);
}
//----------------------------------------------------------------------------//
struct StatEntry {
	unsigned int  in_use;
	unsigned int  pid_descriptor;
	unsigned long ino;
	unsigned int  name_ready;
	unsigned int  name_descriptor;
	unsigned int  fs_descriptor;
	unsigned int  type;
	uint64_t count;
	uint64_t bytes;
	uint64_t ns;
};

#define STAT_ENTRY_CAPACITY 	777777
struct StatEntry __stat_entries[STAT_ENTRY_CAPACITY] = {0};
#if DEBUG_INFO
unsigned int __max_stat_entry_search = 0;
unsigned int __total_stat_entries = 0;
#endif

static unsigned int __get_stat_entry_hash(
		unsigned int pid_descriptor,
		unsigned long ino,
		unsigned int fs_descriptor,
		unsigned int type) {

	unsigned long code =
			(unsigned long)__get_int_hint((int)ino, 0xffffffff) +
			((unsigned long)pid_descriptor << 32) +
			((unsigned long)fs_descriptor << 48) +
			((unsigned long)type << 56);
	return (unsigned int)(code % STAT_ENTRY_CAPACITY);
}

static int __is_stat_entry_the_same(unsigned int pid_descriptor,
									unsigned long ino,
									unsigned int fs_descriptor,
									unsigned int type,
									unsigned int hint) {
	if (__stat_entries[hint].pid_descriptor != pid_descriptor)
		return 0;
	if (__stat_entries[hint].fs_descriptor != fs_descriptor)
		return 0;
	if (__stat_entries[hint].type != type)
		return 0;
	return 1;
}

static struct StatEntry* __allocate_stat_entry(unsigned int pid_descriptor,
											   unsigned long ino,
											   unsigned int fs_descriptor,
											   unsigned int type,
											   unsigned int hint) {
	unsigned int i;
	spin_lock(&atrace_stat_spinlock);
	for (i = 0; i < STAT_ENTRY_CAPACITY; ++i) {
		  if (__is_stat_entry_the_same(pid_descriptor, ino, fs_descriptor, type, hint))
			  break;
		  if (!__stat_entries[hint].in_use) {
			  __stat_entries[hint].in_use = 1;
			  __stat_entries[hint].pid_descriptor = pid_descriptor;
			  __stat_entries[hint].ino = ino;
			  __stat_entries[hint].fs_descriptor = fs_descriptor;
			  __stat_entries[hint].type = type;
#if DEBUG_INFO
			  if (!(__total_stat_entries++ % 100)) {
				  printk("## INFO: stat entries table usage: %d %d%c\n",
						  __total_stat_entries,
						  (__total_stat_entries * 100) / STAT_ENTRY_CAPACITY,
						  '%');
			  }
#endif
			  break;
		  }
		  hint = (hint + 1) % STAT_ENTRY_CAPACITY;
	}
	spin_unlock(&atrace_stat_spinlock);

	if (i >= STAT_ENTRY_CAPACITY) {
		printk("## FATAL: failed to allocate stat entry: %d\n", pid_descriptor);
		return NULL;
	}

	return &__stat_entries[hint];
}


struct StatEntry* __get_stat_entry(struct file* file, unsigned int type) {
	unsigned int hint;
	unsigned int i;
	unsigned long ino;
	unsigned int pid_descriptor = __get_pid_descriptor();
	unsigned int fs_descriptor = __get_fs_descriptor(file);

	if (file)
		ino = file->f_inode->i_ino;
	else
		ino = 0;

	hint = __get_stat_entry_hash(pid_descriptor, ino, fs_descriptor, type);
	for (i = 0; i < STAT_ENTRY_CAPACITY; ++i) {
		  if (!__stat_entries[hint].in_use)
			  return __allocate_stat_entry(pid_descriptor, ino, fs_descriptor, type, hint);
		  if (__is_stat_entry_the_same(pid_descriptor, ino, fs_descriptor, type, hint)) {
#if DEBUG_INFO
			  if (i >=__max_stat_entry_search) {
				  __max_stat_entry_search = i + 1;
				  printk("## INFO: max stat entry search: %d\n", __max_stat_entry_search);
			  }
#endif
			  return &__stat_entries[hint];
		  }
		  hint = (hint + 1) % STAT_ENTRY_CAPACITY;
	}

	printk("## FATAL: failed to resolve stat entry: 0x%lx %d\n", /*address*/ fs_descriptor, type);
	return NULL;
}

static uint64_t srv_count  = 0;
static uint64_t srv_ns = 0;

void __update_file_name(struct file* file, struct StatEntry* entry) {
	char buffer[256];
	const char* ptr;

	entry->name_ready = 1;
	if (file) {
		struct dentry* de = file_dentry(file);
		if (de) {
			ptr = dentry_path_raw(de, buffer, sizeof(buffer));
		} else {
			ptr = "error";
		}
	} else {
		ptr = "nullptr";
	}

	entry->name_descriptor = __get_string_descriptor(ptr);
}

//static int debug_mode = 1;

void __add_stat(struct file* file,
				unsigned int type,
				int bytes,
				uint64_t ns) {
	struct StatEntry* entry;
	uint64_t start = ktime_get_ns();

	if (!arc_tracing_is_on())
		return;

	entry = __get_stat_entry(file, type);
	if (entry) {
		entry->count++;
		entry->bytes += bytes;
		entry->ns += ns;
		if (!(entry->count % 100000))
			refresh_pid_descriptor_name(entry->pid_descriptor);
		if (!entry->name_ready && entry->ns > 25000L)
			__update_file_name(file, entry);
	}

	srv_count++;
	srv_ns += (ktime_get_ns() - start);

	if ((srv_count % 100000) == 0) {
		printk("## srv: %7d khits %5d ms\n",
				(int)(srv_count / 1000L),
				(int)(srv_ns / 1000000L));

	}
}

int _arc_tracing_on = 1;

static void *
arc_t_next(struct seq_file *m, void *v, loff_t *pos) {
	(*pos)++;
	while (*pos < STAT_ENTRY_CAPACITY) {
		if (__stat_entries[(*pos)].in_use)
			return &__stat_entries[(*pos)];
		(*pos)++;
	}

	return NULL;
}

static void *
arc_t_start(struct seq_file *m, loff_t *pos) {
	while (*pos < STAT_ENTRY_CAPACITY) {
		if (__stat_entries[(*pos)].in_use)
			return &__stat_entries[(*pos)];
		(*pos)++;
	}
	return NULL;
}

static void
arc_t_stop(struct seq_file *m, void *p) {
}

static int
arc_t_show(struct seq_file *m, void *v) {
	struct StatEntry *se= v;
	const char* name;
	const char* type;
	char buffer[48];

	if (!se)
		return 0;

	if (se->name_ready) {
		name = __string_descriptors[se->name_descriptor].data;
	} else {
		sprintf(buffer, "inode: %d", se->ino);
		name = buffer;
	}

	switch (se->type) {
	case ARC_TRACE_READ:
		type = "read";
		break;
	case ARC_TRACE_WRITE:
		type = "write";
		break;
	case ARC_TRACE_PG_FAULT:
		type = "pg_fault";
		break;
	case ARC_TRACE_OPEN:
		type = "open";
		break;
	case ARC_TRACE_ADVISE:
		type = "advise";
		break;
	default:
		type = "unknown";
	}

	seq_printf(m,
			"%7ld,%7ld,%7ld,%5d,%32s,%10s,%10s,%5d, %s\n",
			se->count,
			(se->ns / 1000L),
			(se->bytes / 1024L),
			__pid_descriptors[se->pid_descriptor].pid,
			__pid_descriptors[se->pid_descriptor].name,
			__string_descriptors[se->fs_descriptor].data,
			type,
			se->ino,
			name);

	return 0;
}

void arc_tracing_reset(void) {
	memset(__string_descriptors, 0, sizeof(__string_descriptors));
	memset(__pid_descriptors, 0, sizeof(__pid_descriptors));
	memset(__stat_entries, 0, sizeof(__stat_entries));
	printk("## arc tracing reset %ld\n",
			sizeof(__string_descriptors) +
			sizeof(__pid_descriptors) +
			sizeof(__stat_entries));
}

int arc_tracing_is_on(void) {
	return _arc_tracing_on;
}

void arc_tracing_on(void) {
	if (_arc_tracing_on)
		return;
	arc_tracing_reset();
	_arc_tracing_on = 1;
}

void arc_tracing_off(void) {
	_arc_tracing_on = 0;
//	arc_tracing_dump();
}

