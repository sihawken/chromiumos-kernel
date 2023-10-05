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
#include "pkeyutil.h"

stack_t altstack;
int g_pkey;
void *addr1 = (void *)0x5000000;
int sigaltstack_size = 64 * 1024;

void inner()
{
	printf("handle sign done:PKRU=%x\n", read_pkru());
}

void signal_handler_usr1(int signum, siginfo_t *info, void *context)
{
	inner(signum, info, context);
}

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

void reserve_pkeys()
{
	// create a couple of PKEY  first to avoid using 0-2
	int pkey;
	for (int i = 0; i < 10; i++)
	{
		pkey = sys_pkey_alloc(0, 0);
		assert(pkey > 0);
		set_pkey_no_access(pkey);
	}
}

// use altstack + mmap
void register_usr1()
{
	void * ptr;
	int size = sigaltstack_size;
	int ret;

	reserve_pkeys();

	g_pkey = sys_pkey_alloc(0, 0);
	assert(g_pkey > 0);
	printf("use pkey=%d\n", g_pkey);

	//allocate a memory at fixed address
	ptr = mmap(addr1, size, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr == (void *)addr1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ | PROT_WRITE, g_pkey);
	assert(!ret);

	altstack.ss_sp = ptr;
	assert(altstack.ss_sp != 0);
	altstack.ss_flags = 0;
	altstack.ss_size = sigaltstack_size;

	ret = sigaltstack(&altstack, NULL);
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
	register_usr1();

	//allow rw access to altstack.
	set_pkey_rw(g_pkey);
	printf("PKRU(before raise USR1):%x, pid:%d\n", read_pkru(), getpid());
	int ret = raise(SIGUSR1);
	assert(ret == 0);
	printf("PKRU(after sigreturn):%x, pid:%d\n", read_pkru(), getpid());
	sys_pkey_free(g_pkey);
	munmap(addr1, sigaltstack_size);
}

int main(void)
{
	test_signal_usr1();
	return 0;
}
