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
#include "../kselftest.h"

/*
 * need those definition for manually build using gcc.
 * gcc -mxsave  -o sig_alt_stack_asm -O2 -g -std=gnu99 -pthread -Wall sig_alt_stack_asm.c -lrt -ldl -lm
 */
#define FAIL_TEST_IF_FALSE(c) do {\
                if (!(c)) {\
                        ksft_test_result_fail("%s, line:%d\n", __func__, __LINE__);\
                        goto test_end;\
                } \
        } \
        while (0)

#define SKIP_TEST_IF_FALSE(c) do {\
                if (!(c)) {\
                        ksft_test_result_skip("%s, line:%d\n", __func__, __LINE__);\
                        goto test_end;\
                } \
        } \
        while (0)


#define TEST_END_CHECK() {\
                ksft_test_result_pass("%s\n", __func__);\
                return;\
test_end:\
                return;\
}

#ifndef u16
#define u16 __u16
#endif

#ifndef u32
#define u32 __u32
#endif

#ifndef u64
#define u64 __u64
#endif

void asm_usr1_handler(int signum)
__asm__(
	".global asm_usr1_handle\n"
	"asm_handler:\n"
	"	mov %rdx, %r8\n"
	"	xor %eax, %eax\n"
	"	xor %ecx, %ecx\n"
	"	xor %edx, %edx\n"
	"	wrpkru\n"
	"	mov %r8, %rdx\n"
	"	call usr1_handler\n"
	"	ret\n"
);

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
}

unsigned long long g_assumeStackBase; 
unsigned int g_assumeStackSize;

void get_stack_base_size(unsigned long long * stackbase, unsigned int * size) 
{
	void* spaddr;
	spaddr = __builtin_frame_address(0);
	unsigned long long aligned = (unsigned long long) spaddr;
        aligned &= ~0xfffull;
        aligned -= 0x10000;
	*stackbase = aligned;
	*size = 0x12000;
}

void segv_handler(int signum)
{
	printf("inside SEGV handler, signum=%d,(11==SEGV), pkru=%x\n", signum, read_pkru());
	printf("raise SIGABRT, pkru=%x\n", read_pkru());
	raise(SIGABRT);
}

void register_sigsegv()
{
	struct sigaction sa;
	sa.sa_handler = segv_handler;
	sigaction(SIGSEGV, &sa, NULL);
}

void usr1_handler(int signum)
{
	printf("inside usr1 sig signum=%d, pkru=%x\n", signum, read_pkru());
	//print_sigframe_pkru(g_assumeStackBase, g_assumeStackSize);
}

void register_usr1()
{
	struct sigaction sa;
	sa.sa_handler = usr1_handler;
	sigaction(SIGUSR1, &sa, NULL);
}

void test_stack_pkey_with_rw_permission()
{
	int pkru_orig, pkru;
	int status;
	int pkey;

	write_pkru(0x55555554);

	pkey = pkey_alloc(0, 0);
	assert(pkey > 0);

	get_stack_base_size(&g_assumeStackBase, &g_assumeStackSize);
        int ret = pkey_mprotect((void *)g_assumeStackBase, g_assumeStackSize, PROT_READ|PROT_WRITE,pkey);
	printf("add pkey to stack(%llx), size(%x),  ret=%d\n", g_assumeStackBase, g_assumeStackSize, ret);

	// set rw to pkey
	status = pkey_set(pkey, 0);
	assert(!status);

	pkru_orig = read_pkru();
	printf("PKRU(before):%x, pid:%d\n", pkru_orig, getpid());

	register_sigsegv();
	register_usr1();
	
	ret = raise(SIGUSR1);
        FAIL_TEST_IF_FALSE(ret == 0);

	pkru = read_pkru();
	printf("PKRU(after):%x, pid:%d\n", pkru, getpid());

        FAIL_TEST_IF_FALSE(pkru_orig == pkru);

        TEST_END_CHECK();
}

int main(void)
{
        ksft_print_header();
        ksft_print_msg("pid=%d\n", getpid());

	if (pkey_alloc(0, 0) <= 0)
                ksft_exit_skip("pkey not supported \n");

        ksft_set_plan(1);

	test_stack_pkey_with_rw_permission();
	
	return 0;
}
