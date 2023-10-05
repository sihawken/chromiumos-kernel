// SPDX-License-Identifier: GPL-2.0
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
#include <linux/types.h>

#ifdef __i386__

#ifndef SYS_mprotect_key
# define SYS_mprotect_key	380
#endif

#ifndef SYS_pkey_alloc
# define SYS_pkey_alloc		381
# define SYS_pkey_free		382
#endif

#define REG_IP_IDX		REG_EIP
#define si_pkey_offset		0x14

#else

#ifndef SYS_mprotect_key
# define SYS_mprotect_key	329
#endif

#ifndef SYS_pkey_alloc
# define SYS_pkey_alloc		330
# define SYS_pkey_free		331
#endif
#endif

#ifndef u16
#define u16 __u16
#endif

#ifndef u32
#define u32 __u32
#endif

#ifndef u64
#define u64 __u64
#endif

//gcc -mxsave      -o sig -O2 -g -std=gnu99 -pthread -Wall sigoverride.c -lrt -ldl -lm

int sigaltstack_size = 64 * 1024;

extern void *__libc_stack_end;
stack_t altstack;

#ifndef PKEY_DISABLE_ACCESS
# define PKEY_DISABLE_ACCESS	0x1
#endif

#ifndef PKEY_DISABLE_WRITE
# define PKEY_DISABLE_WRITE	0x2
#endif

#define PKEY_BITS_PER_PKEY	2

#define PKEY_BITS (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE)
#define PKEY_NO_ACCESS PKEY_DISABLE_ACCESS
#define PKEY_RO PKEY_DISABLE_WRITE
#define PKEY_RW 0

sigjmp_buf buf;

static inline u32 read_pkru(void)
{
	unsigned int eax, edx;
	unsigned int ecx = 0;
	unsigned pkey_reg;

	asm volatile(".byte 0x0f,0x01,0xee\n\t"
		     : "=a" (eax), "=d" (edx)
		     : "c" (ecx));
	pkey_reg = eax;
	return pkey_reg;
}

static inline void write_pkru(u64 pkey_reg)
{
	unsigned int eax = pkey_reg;
	unsigned int ecx = 0;
	unsigned int edx = 0;

	asm volatile(".byte 0x0f,0x01,0xef\n\t"
		     : : "a" (eax), "c" (ecx), "d" (edx));
	assert(pkey_reg == read_pkru());
}

static inline void set_pkey_rw(int pkey) 
{
	u32 pkru_old = read_pkru();
	u32 pkru_new = pkru_old;
	u32 shift = pkey * PKEY_BITS_PER_PKEY;
	// reset 2 bit to 0
	pkru_new &= ~(PKEY_BITS << shift);
	write_pkru(pkru_new);
}

static inline void set_pkey_ro(int pkey)
{
	u32 pkru_old = read_pkru();
	u32 pkru_new = pkru_old;
	u32 shift = pkey * PKEY_BITS_PER_PKEY;
	// reset 2 bit to 0
	pkru_new &= ~(PKEY_BITS << shift);
	pkru_new |= (PKEY_RO << shift);
	write_pkru(pkru_new);
}

static inline void set_pkey_no_access(int pkey)
{
	u32 pkru_old = read_pkru();
	u32 pkru_new = pkru_old;
	int shift = pkey * PKEY_BITS_PER_PKEY;
	pkru_new &= ~(PKEY_BITS << shift);
	pkru_new |= (PKEY_NO_ACCESS << shift);
	write_pkru(pkru_new);
}

int g_pkey;
void inner()
{
	printf("handle sign done\n");
}

void signal_handler_usr1(int signum, siginfo_t *info, void *context)
{
	inner(signum, info, context);
}

// use altstack + malloc
void setup_sigusr1_1()
{
	altstack.ss_sp = malloc(sigaltstack_size);
	assert(altstack.ss_sp != 0);
	altstack.ss_flags = 0;
	altstack.ss_size = sigaltstack_size;

	int ret = sigaltstack(&altstack, NULL);
	assert(ret == 0);

	/*sigset_t - signals to block while in the handler */
	/* get the old signal mask. */
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = signal_handler_usr1;
	sa.sa_flags = SA_ONSTACK | SA_SIGINFO;
	sigemptyset(&sa.sa_mask);
	ret = sigaction(SIGUSR1, &sa, NULL);
	assert(ret == 0);
}

int sys_pkey_alloc(unsigned long flags, unsigned long init_val)
{
	int ret = syscall(SYS_pkey_alloc, flags, init_val);
	return ret;
}

int sys_pkey_free(unsigned long pkey)
{
	int ret = syscall(SYS_pkey_free, pkey);
	return ret;
}

int sys_mprotect_pkey(void *ptr, size_t size, unsigned long orig_prot,
		      unsigned long pkey)
{
	int sret;

	errno = 0;
	sret = syscall(SYS_mprotect_key, ptr, size, orig_prot, pkey);
	return sret;
}

void *addr1 = (void *)0x5000000;
void *addr2 = (void *)0x5001000;
void *addr3 = (void *)0x5002000;
void *addr4 = (void *)0x5003000;
void setup_single_fixed_address_with_pkey(int size, int *pkeyOut,
					  void **ptrOut)
{
	int pkey;
	void *ptr;
	int ret;

	pkey = sys_pkey_alloc(0, 0);
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr == (void *)addr1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ | PROT_WRITE, pkey);
	assert(!ret);

	*pkeyOut = pkey;
	*ptrOut = ptr;
}

// use altstack + mmap
void setup_sigusr1_2()
{
	void * ptr;
	int pkey;

	// create a couple of PKEY  first to avoid using 0-2
	for (int i = 0; i < 10; i++) {
		pkey = sys_pkey_alloc(0, 0);
		assert(pkey > 0);
		set_pkey_no_access(pkey);
	}

	setup_single_fixed_address_with_pkey(sigaltstack_size, &g_pkey, &ptr);
	printf("use pkey=%x\n", g_pkey);
	set_pkey_rw(g_pkey);

	altstack.ss_sp = ptr;
	assert(altstack.ss_sp != 0);
	altstack.ss_flags = 0;
	altstack.ss_size = sigaltstack_size;

	int ret = sigaltstack(&altstack, NULL);
	assert(ret == 0);

	/*sigset_t - signals to block while in the handler */
	/* get the old signal mask. */
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = signal_handler_usr1;
	sa.sa_flags = SA_ONSTACK | SA_SIGINFO;
	sigemptyset(&sa.sa_mask);
	ret = sigaction(SIGUSR1, &sa, NULL);
	assert(ret == 0);
}

void test_signal_usr1()
{
	setup_sigusr1_2();
	printf("PKRU(before):%x, pid:%d\n", read_pkru(), getpid());
	int ret = raise(SIGUSR1);
	assert(ret == 0);
	sleep(2);
	printf("PKRU(after):%x, pid:%d\n", read_pkru(), getpid());
	sys_pkey_free(g_pkey);
	munmap(addr1, sigaltstack_size);
}

int main(void)
{
	test_signal_usr1();
	printf("PKRU(after) test_signal_usr1:%x\n", read_pkru());
	return 0;
}
