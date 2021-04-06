#include <linux/spinlock.h>
#include <linux/ktime.h>
#include <linux/sched.h>
#include <asm/current.h>

#define XENTRY       512

struct tlog {
	u32 tick;
	u32 pid;
	char *name;
	u32 data0;
	u32 data1;
	u32 data2;
	u32 data3;
	u32 data4;
};

struct klog {
	struct tlog logs[XENTRY];
	int put;
	int get;
	int init;
} llist;

spinlock_t xlock;

void xlog_reset(void)
{
	llist.get = llist.put;
}

void xlog_init(void)
{
	llist.put = 0;
	llist.get = 0;
	llist.init = 1;
	spin_lock_init(&xlock);
}

void xlog(char *name, u32 data0, u32 data1, u32 data2, u32 data3, u32 data4)
{
	unsigned long flags;
	struct tlog *log;
	ktime_t time;

	if (llist.init == 0) {
		spin_lock_init(&xlock);
		llist.init = 1;
	}

	spin_lock_irqsave(&xlock, flags);

	time = ktime_get();

	log = &llist.logs[llist.put];
	log->tick = (u32)ktime_to_us(time);
	log->name = name;
	log->pid = current->pid;
	log->data0 = data0;
	log->data1 = data1;
	log->data2 = data2;
	log->data3 = data3;
	log->data4 = data4;
	llist.put++;
	llist.put %= XENTRY;
	if (llist.put == llist.get) { /* full */
		llist.get++;
		llist.get %= XENTRY;
	}

	spin_unlock_irqrestore(&xlock, flags);
}

void xlog_dump(void)
{
	int gndx;
	unsigned long flags;
	struct tlog *log;

	spin_lock_irqsave(&xlock, flags);
	gndx = llist.get;	
	while (gndx != llist.put) { 
		log = &llist.logs[gndx];
		pr_err("%03d:%03d:pid=%05d %s => %u: %x %x %x %x %x\n",gndx, llist.put, log->pid, log->name, log->tick, (int)log->data0, (int)log->data1, (int)log->data2, (int)log->data3, (int)log->data4);
		gndx++;
		gndx %= XENTRY;
	}
	llist.get = gndx;
	spin_unlock_irqrestore(&xlock, flags);	
} 

