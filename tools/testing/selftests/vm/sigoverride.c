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

//gcc -mxsave      -o sig -O2 -g -std=gnu99 -pthread -Wall sigoverride.c -lrt -ldl -lm

int sigaltstack_size = 64 * 1024;

extern void *__libc_stack_end;
stack_t altstack;

static inline unsigned int __read_pkey_reg(void)
{
	unsigned int eax, edx;
	unsigned int ecx = 0;
	unsigned int pkey_reg;

	asm volatile(".byte 0x0f,0x01,0xee\n\t"
		     : "=a" (eax), "=d" (edx)
		     : "c" (ecx));
	pkey_reg = eax;
	return pkey_reg;
}

void inner()
{
	printf(">>>>===============SIGUSR1============================\n");

#if 0
	unsigned long stackbase = (unsigned long) altstack.ss_sp;
	unsigned long stacktop = (unsigned long) altstack.ss_sp + altstack.ss_size;
	printf("PKRU: %x\n", __read_pkey_reg());
	void *stack_ptr;
	asm("movq %%rsp,%0" : "=r"(stack_ptr));
	printf("stackbase=%lx, stack_ptr=%lx, stacktop=%lx, PKRU=%x\n",  stackbase, (unsigned long)stack_ptr, stacktop, __read_pkey_reg());

	//search signal stack for PKRU pattern:0xCCCC0000
	for (unsigned long itr = stacktop; itr >= stackbase; itr=itr-4) {
		unsigned int val = *(unsigned int *) itr;
		if (val == 0x46505845) {
			printf("found majic2 at offset %lx, modify PKRU at offset majic2-8\n",stacktop-itr);
			// majic2 is at offset 38, PKRU is at offset 40.
			*(unsigned int *) (itr-8) = 0xcc00cc00;
		}
		/*
		   if (val != 0 || stacktop-itr <= 0x30) printf("%lx:%x\n",itr,val);
		// offset 8f0
		if (val == 0x46505853) printf("found majic1 at offset %lx\n",stacktop-itr);
		// offset 40
		if (val == 0xCCCC0000) printf("found 0xCCCC0000 at offset %lx\n",stacktop-itr);
		// offset 40
		if (val == 0xccffffcc) printf("found ccfffffcc at offset %lx\n",stacktop-itr);
		// offset 38
		if (val == 0xccffffcc) {
		// override 
		 *(unsigned int *) itr = 0xcc00cc00;
		 printf("found ccfffffcc at offset %lx, override to 0xcc00cc00\n",stacktop-itr);
		 }	
		 if (val == 0x46505845) {
		 printf("found majic2 at offset %lx\n",stacktop-itr);
		 }
		 */
	}
#endif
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
	int pkey;
	void * ptr;

	setup_single_fixed_address_with_pkey(sigaltstack_size, &pkey, &ptr);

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
	printf("raise SIGUSR1=%d, PKRU:%x\n", SIGUSR1, __read_pkey_reg());
	int ret = raise(SIGUSR1);
	assert(ret == 0);
	sleep(1);
}

int main(void)
{
	printf("PKRU(before):%x, pid:%d\n", __read_pkey_reg(), getpid());
	test_signal_usr1();
	printf("PKRU(after):%x\n", __read_pkey_reg());

	return 0;
}
