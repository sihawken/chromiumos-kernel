/*
 * Copyright (C) 2011 Chromium OS Authors <chromium-os-dev@chromium.org>
 *
 * Generate definitions needed by C language modules from data resident
 * in assembly language modules. Nothing exported here should be supplied
 * by any C language headers in common use.
 *
 * This code generates raw asm output which is post-processed to extract
 * and format the required data.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#define COMPILE_OFFSETS

#include <linux/kbuild.h>

/*
 * Make sure that the compiler and target are compatible.
 */
#if defined(__APCS_26__)
#error Sorry, your compiler targets APCS-26 but this kernel requires APCS-32
#endif
/*
 * GCC 3.0, 3.1: general bad code generation.
 * GCC 3.2.0: incorrect function argument offset calculation.
 * GCC 3.2.x: miscompiles NEW_AUX_ENT in fs/binfmt_elf.c
 *            (http://gcc.gnu.org/PR8896) and incorrect structure
 *	      initialisation in fs/jffs2/erase.c
 */
#if (__GNUC__ == 3 && __GNUC_MINOR__ < 3)
#error Your compiler is too buggy; it is known to miscompile kernels.
#error    Known good compilers: 3.3
#endif

#define CALL(x) 1 +
#define syscalls_counted
#define NO_PAD_SYSCALLS 1
static const long syscall_count =
	#include "calls.S"
	0;

int main(void)
{
	DEFINE(__NR_syscall_max, syscall_count - 1);
	return 0;
}
