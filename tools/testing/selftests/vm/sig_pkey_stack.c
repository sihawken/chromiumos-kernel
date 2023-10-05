// SPDX-License-Identifier: GPL-2.0
// cat /proc/$(pgrep pkey)/maps
#define _GNU_SOURCE
#include <sys/mman.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <stdbool.h>
#include "../kselftest.h"
#include <syscall.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "pkeyutil.h"

char str[4096] = "Hello world !";
void printstr()
{
	printf("str at (0x%p) is (%s)\n",str,str);
}

void modify_str()
{
	printf("str at (0x%p) is about to be modified\n",str);
	* (char *)(str) = 'h';
	printf("str at (0x%p) is modified \n",str);
}

void reserve_pkeys()
{
	int pkey;
	for (int i = 0; i < 8; i++)
	{
		pkey = sys_pkey_alloc(0, 0);
		assert(pkey > 0);
		set_pkey_no_access(pkey);
	}
}

void protect_stack_with_pkey(int pkey)
{
	void* spaddr;
	spaddr = __builtin_frame_address(0);
	unsigned long long aligned = (unsigned long long) spaddr;
        aligned &= ~0xfffull;
        aligned -= 0x10000;
	printf("add pkey to stack %llx \n", aligned);
	getchar();
        int ret = sys_mprotect_pkey((void *)aligned,0x12000, PROT_READ|PROT_WRITE,pkey);
}

int g_pkey;
void protect_stack_with_pkey_rw()
{
	g_pkey = sys_pkey_alloc(0, 0);
	assert(g_pkey > 0);
	printf("use pkey=%d\n",g_pkey);
	protect_stack_with_pkey(g_pkey);
	set_pkey_rw(g_pkey);
	printf("pkru=%x\n",read_pkru());

	printstr();
}

void segv_handler(int signum)
{
	if (signum == 11) {
		printf("received SEGV, pkru=%x\n", read_pkru());
	}
	set_pkey_rw(g_pkey);
	printf("add rw to PKRU, pkru=%x\n", read_pkru());
	//modify PKRU here has no use, because sigframe store PKRU.
	//coment out below to see forever loop of SEGV.
	raise(SIGABRT);
	//However, it is possible to modify PKRU directly from sigframe.
}

void register_sigsegv()
{
	struct sigaction sa;
	sa.sa_handler = segv_handler;
	sigaction(SIGSEGV, &sa, NULL);
}

void usr1_handler(int signum)
{
	printf("received sig %d, pkru=%x\n", signum, read_pkru());
}

void register_usr1()
{
	struct sigaction sa;
	sa.sa_handler = usr1_handler;
	sigaction(SIGUSR1, &sa, NULL);
}

void protect_stack_with_pkey_rw_with_sig()
{
	protect_stack_with_pkey_rw();
	register_sigsegv();
	register_usr1();
	printf("raise SIGUSR1, pkru=%x\n", read_pkru());
	raise(SIGUSR1);
}

int main(int argc, char **argv)
{
	reserve_pkeys();
	//protect_stack_with_pkey_rw();
	protect_stack_with_pkey_rw_with_sig();
}
