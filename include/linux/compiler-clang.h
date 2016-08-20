#ifndef __LINUX_COMPILER_H
#error "Please don't include <linux/compiler-clang.h> directly, include <linux/compiler.h> instead."
#endif

#ifdef __clang__
/* Some compiler specific definitions are overwritten here
 * for Clang compiler
 */

#ifdef uninitialized_var
#undef uninitialized_var
#define uninitialized_var(x) x = *(&(x))
#endif

/*
 * Clang pragmas for suppressing compiler diagnostics.
 * Unfortunately there appears to be no way to use a macro
 * construct a parameterized "clang diagnostic ignored" pragma
 * so we have to provide explcit definitions here for all of
 * the warnings that we care about.
 */
#define CLANG_DIAGNOSTIC_PUSH	_Pragma("clang diagnostic push")
#define CLANG_DIAGNOSTIC_POP	_Pragma("clang diagnostic pop")
#define CLANG_DIAGNOSTIC_IGNORE_SHIFT_COUNT_OVERFLOW \
	_Pragma("clang diagnostic ignored \"-Wshift-count-overflow\"")

#else

/*
 * If we aren't using Clang we need empty definitions for these
 * macros to stop gcc complaining about unknown pragmas.
 */
#define CLANG_DIAGNOSTIC_PUSH
#define CLANG_DIAGNOSTIC_POP
#define CLANG_DIAGNOSTIC_IGNORE_SHIFT_COUNT_OVERFLOW

#endif
