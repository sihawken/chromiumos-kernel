
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>

#include "i915_lightup.h"
#include "i915_reg.h"

static void i915_io_udelay(unsigned long delay) {
	usleep_range(delay / 2, delay);
}

enum {
	vmsg = 1, vio = 2, vspin = 4,
};

static int verbose = vio; //vmsg ;

static unsigned int *mmio;
static unsigned int graphics;
static unsigned int addrport;
static unsigned int dataport;
static unsigned int physbase;

static unsigned int READ32(unsigned int addr)
{
	unsigned int val;
	outl(addr, addrport);
	val = inl(dataport);
	return val;
}

static void WRITE32(unsigned int val, unsigned int addr)
{
	outl(addr, addrport);
	outl(val, dataport);
}

/*
2560
4 words per
4 *p
10240
4k bytes per page
4096/p
2.50
1700 lines
1700 * p
4250.00
PTEs
*/

#if 0	// Doesn't really work.
static void setgtt(int start, int end, unsigned long base, int inc)
{
	int i;

	for(i = start; i < end; i++){
		u32 word = base + i * inc;
		WRITE32(word | 1, (i * 4) | 1);
	}
}
#endif

static char *regname(unsigned long addr)
{
	static char name[16];
	sprintf(name, "0x%lx", addr);
	return name;
}

ktime_t globalstart;
static unsigned long globalmicroseconds(void)
{
	ktime_t calltime = ktime_get();
	unsigned long long usecs64 = ktime_to_ns(ktime_sub(calltime, globalstart));
	do_div(usecs64, NSEC_PER_USEC);

	return usecs64;
}

//extern struct i915_lightup_op *i915_lightup_ops;
#include "i915_lightup_ops.c"

int i915_lightup(unsigned int pphysbase,
		 unsigned int piobase,
		 unsigned int pmmio,
		 unsigned int pgfx)
{
	int i, prev = 0;
	const struct i915_lightup_op *id, *lastidread = 0;
	unsigned long u, t;
	static unsigned long times[4096];

	/*
		lspci -v -v -v -s 0:2.0
		addrport = region 4   - IO port address:    0x1000
		mmio = region 0       - not currently used: 0xe0000000
		graphics = region 2   - virtual addr of buffer: 0xd0000000

		physbase = `setpci -s 0:2.0 5c.l` & 0xfffffffe
		e.g. if output is "ada00001", physbase = ada00000
	*/

	mmio = (void *)pmmio;
	addrport = piobase;
	dataport = addrport + 4;
	physbase = pphysbase;
	graphics = pgfx;
	printk(KERN_ERR
		"i915_lightup: graphic=0x%p, mmio=0x%p, "
		"addrport=0x%04x physbase=0x%08x\n",
			(void *)graphics, mmio, addrport, physbase);

	globalstart = ktime_get();

	/* state machine! */
	for(i = 0, id = i915_lightup_ops; id->op != I915_OP_END; i++, id++) {
		switch(id->op){
		case M:
			if (verbose & vmsg) printk(KERN_ERR "%ld: %s\n",
				globalmicroseconds(), id->msg);
			break;
		case R:
			u = READ32(id->addr);
			if (verbose & vio)printk(KERN_ERR "%s: Got %08lx, expect %08lx\n",
				regname(id->addr), u, id->data);
			/* we're looking for something. */
			if (lastidread && lastidread->addr == id->addr){
				/* they're going to be polling.
				 * just do it 1000 times
				 */
				for(t = 0; t < 1000 && id->data != u; t++){
					u = READ32(id->addr);
				}
				if (verbose & vspin) printk(KERN_ERR
						"%s: # loops %ld got %08lx want %08lx\n",
						regname(id->addr),
						t, u, id->data);
			}
			lastidread = id;
			break;
		case W:
			if (verbose & vio)printk(KERN_ERR "%s: outl %08lx\n", regname(id->addr),
									id->data);
			WRITE32(id->data, id->addr);
			if (id->addr == PCH_PP_CONTROL){
				switch(id->data & 0xf){
					case 8: break;
					case 7: break;
					default: i915_io_udelay(100000);
				}
			}
			break;
		case V:
			if (id->count < 8){
				prev = verbose;
				verbose = id->count;
			} else {
				verbose = prev;
			}
			break;
		case I:
			break;
		default:
			printk(KERN_ERR "BAD TABLE, opcode %d @ %d\n", id->op, i);
			return -1;
		}
		if (id->udelay)
			i915_io_udelay(id->udelay);
		times[i] = globalmicroseconds();
	}

#if 0	// This stuff doesn't really work.
	setgtt(0, 4520, physbase, 4096);
	printk(KERN_ERR "memset %p to 0 for %d bytes\n",
				(void *)graphics, 4520*4096);
	memset((void *)graphics, 0, 4520*4096);
	printk(KERN_ERR "%ld microseconds\n", globalmicroseconds());
#endif
	return 0;
}
