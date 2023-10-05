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

void read_modify_read()
{
	printstr();
	modify_str();
	printstr();
}

void reserve_pkeys()
{
	int pkey;
	for (int i = 0; i < 2; i++)
	{
		pkey = sys_pkey_alloc(0, 0);
		assert(pkey > 0);
		set_pkey_no_access(pkey);
	}
}

void protect_str_with_pkey(int pkey)
{
        unsigned long long aligned = (unsigned long long) str;
        aligned &= ~0xfffull;
        int ret = sys_mprotect_pkey((void *)aligned,0x1000, PROT_READ|PROT_WRITE,pkey);
	assert(ret==0);
}

void protect_str_with_pkey_rw()
{
	int pkey;
	reserve_pkeys();
	pkey = sys_pkey_alloc(0, 0);
	assert(pkey > 0);
	protect_str_with_pkey(pkey);
	set_pkey_rw(pkey);
	printf("pkur=%x\n",read_pkru());
	printstr();
	modify_str();
	printstr();
}

int g_pkey;
void protect_str_with_pkey_write_fail()
{
	reserve_pkeys();
	g_pkey = sys_pkey_alloc(0, 0);
	assert(g_pkey > 0);
	protect_str_with_pkey(g_pkey);
	set_pkey_ro(g_pkey);
	printf("pkur=%x\n",read_pkru());
	printstr();
	modify_str();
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

void protect_str_with_pkey_write_fail_catch_signal()
{
	int pkey;
	reserve_pkeys();
	pkey = sys_pkey_alloc(0, 0);
	assert(pkey > 0);
	protect_str_with_pkey(pkey);
	set_pkey_ro(pkey);
	printf("pkur=%x\n",read_pkru());
	printstr();

	register_sigsegv();

	modify_str();
	printstr();
}

int main(int argc, char **argv)
{
	//read_modify_read();
	//protect_str_with_pkey_rw();
	//protect_str_with_pkey_write_fail();
	protect_str_with_pkey_write_fail_catch_signal();
}
