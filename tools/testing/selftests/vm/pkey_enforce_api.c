// SPDX-License-Identifier: GPL-2.0
/*
 * Tests Memory Protection Keys (see Documentation/core-api/protection-keys.rst)
 *
 * There are examples in here of:
 *  * how to set protection keys on memory
 *  * how to set/clear bits in pkey registers (the pkey_value register)
 *  * how to handle SEGV_PKUERR signals and extract pkey-relevant
 *    information from the siginfo
 *
 * Things to add:
 *	make sure KSM and KSM COW breaking works
 *	prefault pages in at malloc, or not
 *	protect MPX bounds tables with protection keys?
 *	make sure VMA splitting/merging is working correctly
 *	OOMs can destroy mm->mmap (see exit_mmap()), so make sure it is immune to pkeys
 *	look for pkey "leaks" where it is still set on a VMA but "freed" back to the kernel
 *	do a plain mprotect() to a mprotect_pkey() area and make sure the pkey sticks
 *
 * Compile like this:
 *	gcc -mxsave      -o protection_keys    -O2 -g -std=gnu99 -pthread -Wall protection_keys.c -lrt -ldl -lm
 *	gcc -mxsave -m32 -o protection_keys_32 -O2 -g -std=gnu99 -pthread -Wall protection_keys.c -lrt -ldl -lm
 */
#define _GNU_SOURCE
#define __SANE_USERSPACE_TYPES__
#include <errno.h>
#include <linux/elf.h>
#include <linux/futex.h>
#include <time.h>
#include <sys/time.h>
#include <sys/syscall.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <signal.h>
#include <assert.h>
#include <stdlib.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <setjmp.h>
#include "../kselftest.h"

#define dprintf0(args...) printf(args)
#define dprintf1(args...) printf(args)
#define dprintf2(args...) printf(args)
#define dprintf3(args...) printf(args)
#define dprintf4(args...) printf(args)

#ifndef u16
#define u16 __u16
#endif

#ifndef u32
#define u32 __u32
#endif

#ifndef u64
#define u64 __u64
#endif

#include "pkey-x86.h"

#ifndef PKEY_ENFORCE_API
#define PKEY_ENFORCE_API 1
#endif

#define PKEY_MASK (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE)
static inline int is_pkeys_supported(void)
{
	/* check if the cpu supports pkeys */
	if (!cpu_has_pkeys()) {
		printf("SKIP: %s: no CPU support\n", __func__);
		return 0;
	}
	return 1;
}

static inline u64 set_pkey_bits(u64 reg, int pkey, u64 flags)
{
	u32 shift = pkey_bit_position(pkey);
	/* mask out bits from pkey in old value */
	reg &= ~((u64)PKEY_MASK << shift);
	/* OR in new bits for pkey */
	reg |= (flags & PKEY_MASK) << shift;
	return reg;
}

static inline u64 get_pkey_bits(u64 reg, int pkey)
{
	u32 shift = pkey_bit_position(pkey);
	/*
         * shift down the relevant bits to the lowest two, then
         * mask off all the other higher bits
         */
	return ((reg >> shift) & PKEY_MASK);
}

static u32 get_pkey(int pkey)
{
	return (u32)get_pkey_bits(__read_pkey_reg(), pkey);
}

static void set_pkey(int pkey, unsigned long pkey_value)
{
	u32 mask = (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE);
	u64 new_pkey_reg;

	assert(!(pkey_value & ~mask));
	new_pkey_reg = set_pkey_bits(__read_pkey_reg(), pkey, pkey_value);
	__write_pkey_reg(new_pkey_reg);
}

void pkey_disable_set(int pkey, int value)
{
	int pkey_new;
	assert(value & (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE));

	pkey_new = get_pkey(pkey);
	pkey_new |= value;
	set_pkey(pkey, pkey_new);
}

void pkey_disable_clear(int pkey, int value)
{
	int pkey_new;
	assert(value & (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE));

	pkey_new = get_pkey(pkey);
	pkey_new &= ~value;

	set_pkey(pkey, pkey_new);
}

void pkey_write_allow(int pkey)
{
	pkey_disable_clear(pkey, PKEY_DISABLE_WRITE);
}
void pkey_write_deny(int pkey)
{
	pkey_disable_set(pkey, PKEY_DISABLE_WRITE);
}
void pkey_access_allow(int pkey)
{
	pkey_disable_clear(pkey, PKEY_DISABLE_ACCESS);
}
void pkey_access_deny(int pkey)
{
	pkey_disable_set(pkey, PKEY_DISABLE_ACCESS);
}

int sys_mprotect(void *ptr, size_t size, unsigned long prot)
{
	int sret;

	printf("%s(0x%p, %zx, prot=%lx)\n", __func__, ptr, size, prot);

	errno = 0;
	sret = syscall(SYS_mprotect_key, ptr, size, prot);
	if (errno) {
		printf("SYS_mprotect sret: %d\n", sret);
		printf("SYS_mprotect prot: 0x%lx\n", prot);
		printf("SYS_mprotect failed, errno: %d\n", errno);
	}
	return sret;
}

int sys_mprotect_pkey(void *ptr, size_t size, unsigned long orig_prot,
		      unsigned long pkey)
{
	int sret;

	printf("%s(0x%p, %zx, prot=%lx, pkey=%lx)\n", __func__, ptr, size,
	       orig_prot, pkey);

	errno = 0;
	sret = syscall(SYS_mprotect_key, ptr, size, orig_prot, pkey);
	if (errno) {
		printf("SYS_mprotect_key sret: %d\n", sret);
		printf("SYS_mprotect_key prot: 0x%lx\n", orig_prot);
		printf("SYS_mprotect_key failed, errno: %d\n", errno);
	}
	return sret;
}

int sys_pkey_alloc(unsigned long flags, unsigned long init_val)
{
	int ret = syscall(SYS_pkey_alloc, flags, init_val);
	printf("%s(flags=%lx, init_val=%lx) syscall ret: %d errno: %d\n",
	       __func__, flags, init_val, ret, errno);
	return ret;
}

int sys_pkey_free(unsigned long pkey)
{
	int ret = syscall(SYS_pkey_free, pkey);
	printf("%s(pkey=%ld) syscall ret: %d\n", __func__, pkey, ret);
	return ret;
}

void signal_handler(int signum, siginfo_t *si, void *vucontext)
{
	printf("%s() signum:%d \n", __func__, signum);
}

void setup_handler(void)
{
	int r, rs;
	struct sigaction newact;
	struct sigaction oldact;

	/* #PF is mapped to sigsegv */
	int signum = SIGSEGV;

	newact.sa_handler = 0;
	newact.sa_sigaction = signal_handler;

	/*sigset_t - signals to block while in the handler */
	/* get the old signal mask. */
	rs = sigprocmask(SIG_SETMASK, 0, &newact.sa_mask);
	assert(rs == 0);

	/* call sa_sigaction, not sa_handler*/
	newact.sa_flags = SA_SIGINFO;

	newact.sa_restorer = 0; /* void(*)(), obsolete */
	r = sigaction(signum, &newact, &oldact);
	assert(r == 0);
}

void test_pkey_alloc(bool enforced)
{
	int ret;
	printf("%s, enforced=%d\n", __func__, enforced);
	ret = sys_pkey_alloc(0, 0);
	assert(ret > 0);
	ret = sys_pkey_free(ret);
	assert(ret == 0);

	if (enforced) {
		ret = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
		assert(ret > 0);
		ret = sys_pkey_free(ret);
		assert(ret == 0);

		// invalid flag.
		ret = sys_pkey_alloc(0x4, 0);
		assert(ret != 0);
	}
	printf("%s pass\n", __func__);
}

void test_mprotect_enforce_single_address(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;

	printf("%s, enforced=%d\n", __func__, enforced);
	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(NULL, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr != (void *)-1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ, pkey);
	assert(!ret);

	// disable write access.
	pkey_write_deny(pkey);

	ret = sys_mprotect_pkey(ptr, size, PROT_READ | PROT_WRITE, pkey);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(ptr, size, PROT_READ | PROT_WRITE);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(ret == 0);
	}

	pkey_write_allow(pkey);

	ret = munmap(ptr, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void *addr1 = (void *)0x5000000;
void *addr2 = (void *)0x5001000;
void *addr3 = (void *)0x5002000;
void *addr4 = (void *)0x5003000;

void test_mprotect_enforce_two_address_merge(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);

	// disable write.
	pkey_write_deny(pkey);

	// merge address from the first and the second mmap.
	ret = sys_mprotect(ptr, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	// munmap and mmap is 1:1 mapping, we can't merge address during munmap.
	ret = munmap(ptr, size);
	assert(!ret);

	ret = munmap(ptr2, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_mprotect_enforce_two_address_deny_second(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign pkey to the second page.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// modify to the first mmap is allowed.
	ret = sys_mprotect(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// modify to the second mmap is protected by pkey.
	ret = sys_mprotect(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	// mprotect support merge, we are going to make sure we don't regress.
	ret = sys_mprotect_pkey(addr1, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(addr1, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}
	pkey_write_allow(pkey);

	// munmap and mmap is 1:1 mapping, we can't merge address during munmap.
	ret = munmap(ptr, size);
	assert(!ret);

	ret = munmap(ptr2, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

//Allocate a 4 page memory, then mprotect_pkey the second page.
void test_mprotect_vma_middle_addr(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	// allocate 4 pages.
	ptr = mmap(addr1, size * 4, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the second address.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// modify to the first page is allowed.
	ret = sys_mprotect(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// modify to the second page is protected by pkey.
	ret = sys_mprotect(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	// modify to the third/fouth page is allowed.
	ret = sys_mprotect(addr3, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// mprotect support merge, we are going to make sure we don't regress.
	ret = sys_mprotect_pkey(addr1, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(ptr, size * 4, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}
	pkey_write_allow(pkey);

	// munmap and mmap is 1:1 mapping, we can't merge address during munmap.
	ret = munmap(ptr, size * 4);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_mprotect_overflow_addr(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// mprotect 4 pages, will fail.
	ret = sys_mprotect(addr1, size * 4, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(ret < 0);

	ret = sys_mprotect_pkey(addr1, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(ret < 0);

	pkey_write_allow(pkey);

	ret = munmap(addr1, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_munmap_single_address(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;

	printf("%s, enforced=%d\n", __func__, enforced);
	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(NULL, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr != (void *)-1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ, pkey);
	assert(!ret);

	// disable write access.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (!enforced) {
		ret = munmap(ptr, size);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_munmap_two_address_merge(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);

	// disable write.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size * 2);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	if (!enforced) {
		ret = munmap(ptr, size);
		assert(!ret);

		ret = munmap(ptr2, size);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_munmap_two_address_deny_second(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign pkey to the second page.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size * 2);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	if (!enforced) {
		ret = munmap(ptr, size);
		assert(!ret);

		ret = munmap(ptr2, size);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

//Allocate a 4 page memory, then mprotect_pkey the second page.
void test_munmap_vma_middle_addr(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	// allocate 4 pages.
	ptr = mmap(addr1, size * 4, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the second address.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// mprotect support merge, we are going to make sure we don't regress.
	ret = munmap(addr1, size * 4);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	if (!enforced) {
		ret = munmap(ptr, size * 4);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

void test_munmap_overflow_addr(bool enforced)
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, enforced);

	if (enforced) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// Interesting enough, this is allowed, even the other 3 pages are not allocated.
	ret = munmap(addr1, size * 4);
	if (enforced) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (!enforced) {
		ret = munmap(addr1, size);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// leave write-deny only pkey and see if program can exit properly, this is manual test
void test_exit_munmap_disable_write()
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, true);

	pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	ret = munmap(addr1, size);
	assert(ret < 0);
}

// leave write-deny only pkey and see if program can exit properly, this is manual test
void test_exit_munmap_disable_all()
{
	int pkey;
	int ret;
	int *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforced=%d\n", __func__, true);

	pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr != (void *)-1);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_access_deny(pkey);

	ret = munmap(addr1, size);
	assert(ret < 0);
}
void test_enforce_api()
{
	test_pkey_alloc(false);

	test_mprotect_enforce_single_address(false);
	test_mprotect_enforce_two_address_merge(false);
	test_mprotect_enforce_two_address_deny_second(false);
	test_mprotect_vma_middle_addr(false);
	test_mprotect_overflow_addr(false);

	test_munmap_single_address(false);
	test_munmap_two_address_merge(false);
	test_munmap_two_address_deny_second(false);
	test_munmap_vma_middle_addr(false);
	test_munmap_overflow_addr(false);

	test_pkey_alloc(true);

	test_mprotect_enforce_single_address(true);
	test_mprotect_enforce_two_address_merge(true);
	test_mprotect_enforce_two_address_deny_second(true);
	test_mprotect_vma_middle_addr(false);
	test_mprotect_overflow_addr(false);

	test_munmap_single_address(true);
	test_munmap_two_address_merge(true);
	test_munmap_two_address_deny_second(true);
	test_munmap_vma_middle_addr(true);
	test_munmap_overflow_addr(true);

	test_exit_munmap_disable_write();
	//test_exit_munmap_disable_all();
}

int main(void)
{
	int pkeys_supported = is_pkeys_supported();
	printf("has pkeys: %d\n", pkeys_supported);
	if (!pkeys_supported) {
		printf("PKEY not supported, skip the test.\n");
		exit(0);
	}

	//setup_handler();
	test_enforce_api();
	printf("done (all tests OK)\n");
	return 0;
}
