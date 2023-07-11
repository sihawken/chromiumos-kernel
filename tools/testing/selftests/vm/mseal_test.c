// SPDX-License-Identifier: GPL-2.0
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

#define LOG_TEST_ENTER()                                                       \
	{                                                                      \
		printf("%s\n", __func__);                                      \
	}

static int sys_mseal(void *start, size_t len, int flags)
{
	int sret;
	errno = 0;
	sret = syscall(__NR_mseal, start, len, flags);
	return sret;
}

int sys_mprotect(void *ptr, size_t size, unsigned long prot)
{
	int sret;
	errno = 0;
	sret = syscall(SYS_mprotect, ptr, size, prot);
	return sret;
}

int sys_munmap(void *ptr, size_t size)
{
	int sret;
	errno = 0;
	sret = syscall(SYS_munmap, ptr, size);
	return sret;
}

void *addr1 = (void *)0x50000000;
void *addr2 = (void *)0x50004000;
void *addr3 = (void *)0x50008000;
void setup_single_address(int size, void **ptrOut)
{
	void *ptr;

	ptr = mmap(addr1, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr == (void *)addr1);

	//ptr = mmap(NULL, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	//assert(ptr != (void *)-1);
	*ptrOut = ptr;
}

void clean_single_address(void *ptr, int size)
{
	int ret;
	ret = munmap(ptr, size);
	assert(!ret);
}

void seal_single_address(void *ptr, int size)
{
	int ret;
	ret = sys_mseal(ptr, size, 0);
	assert(!ret);
}

static void test_seal()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, size);
	clean_single_address(ptr, size);
}

static void test_seal_invalid_input()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	/* invalid flag */
	ret = sys_mseal(ptr, size, 0x4);
	assert(ret < 0);

	ret = sys_mseal(ptr, size, 0x5);
	assert(ret < 0);

	ret = sys_mseal(ptr, size, 0x6);
	assert(ret < 0);

	/* unaligned address */
	ret = sys_mseal(ptr + 1, 2 * page_size, 0);
	assert(ret < 0);

	/* length too big */
	ret = sys_mseal(ptr, 5 * page_size, 0);
	assert(ret < 0);

	/* start is before valid VMA */
	ret = sys_mseal(ptr - page_size, 5 * page_size, 0);
	assert(ret < 0);

	clean_single_address(ptr, size);
}

static void test_seal_zero_length()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	ret = sys_mseal(ptr, 0, 0);
	assert(!ret);

	clean_single_address(ptr, size);
}

static void test_seal_twice()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, size);

	ret = sys_mseal(ptr, size, 0);
	assert(ret < 0);

	ret = sys_mprotect(ptr, size, PROT_READ | PROT_WRITE);
	assert(ret < 0);
	clean_single_address(ptr, size);
}

static void test_seal_mprotect()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, size);

	ret = sys_mprotect(ptr, size, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	clean_single_address(ptr, size);
}

static void test_seal_split_start()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr + page_size, 3 * page_size);

	ret = sys_mprotect(ptr, page_size, PROT_READ | PROT_WRITE);
	assert(!ret);

	ret = sys_mprotect(ptr + page_size, page_size * 3,
			   PROT_READ | PROT_WRITE);
	assert(ret < 0);

	clean_single_address(ptr, size);
}

static void test_seal_split_end()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, 3 * page_size);

	ret = sys_mprotect(ptr, page_size * 3, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + page_size * 3, page_size,
			   PROT_READ | PROT_WRITE);
	assert(!ret);

	clean_single_address(ptr, size);
}

static void test_seal_unalign_len()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, page_size * 2 - 1);

	ret = sys_mprotect(ptr, page_size * 2, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + page_size * 2, page_size,
			   PROT_READ | PROT_WRITE);
	assert(!ret);

	clean_single_address(ptr, size);
}

static void test_seal_unalign_len_variant_2()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);
	seal_single_address(ptr, page_size * 2 + 1);

	ret = sys_mprotect(ptr, page_size * 3, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + page_size * 3, page_size,
			   PROT_READ | PROT_WRITE);
	assert(!ret);

	clean_single_address(ptr, size);
}

static void test_seal_two_vma()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	/* use mprotect to split */
	ret = sys_mprotect(ptr, page_size * 2, PROT_READ | PROT_WRITE);
	assert(!ret);

	seal_single_address(ptr, page_size * 4);

	ret = sys_mprotect(ptr, page_size * 2, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + page_size * 2, page_size * 2,
			   PROT_READ | PROT_WRITE);
	assert(ret < 0);

	clean_single_address(ptr, size);
}

static void test_seal_two_vma_with_split()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	ret = sys_mprotect(ptr, page_size * 2, PROT_READ | PROT_WRITE);
	assert(!ret);

	seal_single_address(ptr + page_size, page_size * 2);

	ret = sys_mprotect(ptr, page_size, PROT_READ | PROT_WRITE);
	assert(!ret);

	ret = sys_mprotect(ptr + page_size, page_size, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + 2 * page_size, page_size,
			   PROT_READ | PROT_WRITE);
	assert(ret < 0);

	ret = sys_mprotect(ptr + 3 * page_size, page_size,
			   PROT_READ | PROT_WRITE);
	assert(!ret);

	clean_single_address(ptr, size);
}

static void test_seal_partial_mprotect()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	seal_single_address(ptr, page_size);

	ret = sys_mprotect(ptr, 2 * page_size, PROT_READ | PROT_WRITE);
	assert(ret < 0);

	clean_single_address(ptr, size);
}

static void test_seal_two_vma_with_gap()
{
	LOG_TEST_ENTER();
	void *ptr;
	unsigned long page_size = getpagesize();
	unsigned long size = 4 * page_size;
	int ret;

	setup_single_address(size, &ptr);

	ret = sys_mprotect(ptr, page_size, PROT_READ | PROT_WRITE);
	assert(!ret);

	ret = sys_mprotect(ptr + 3 * page_size, page_size,
			   PROT_READ | PROT_WRITE);
	assert(!ret);

	ret = sys_munmap(ptr + page_size, 2 * page_size);
	assert(!ret);

	ret = sys_mprotect(ptr, 4 * page_size, PROT_READ);
	assert(ret < 0);

	ret = sys_mseal(ptr, 4 * page_size, 0);
	assert(ret < 0);

	ret = sys_mprotect(ptr, page_size, PROT_READ);
	assert(ret < 0);

	ret = sys_mprotect(ptr + 3 * page_size, page_size, PROT_READ);
	assert(ret == 0);

	clean_single_address(ptr, size);
}

int main(int argc, char **argv)
{
	test_seal();
	test_seal_mprotect();
	test_seal_zero_length();
	test_seal_twice();
	test_seal_split_start();
	test_seal_split_end();
	test_seal_unalign_len();
	test_seal_unalign_len_variant_2();
	test_seal_invalid_input();

	test_seal_two_vma();
	test_seal_two_vma_with_split();
	test_seal_partial_mprotect();
	test_seal_two_vma_with_gap();

	return 0;
}
