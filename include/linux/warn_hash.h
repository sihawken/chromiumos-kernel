#ifndef _LINUX_WARN_HASH_H
#define _LINUX_WARN_HASH_H

#ifdef CONFIG_DEBUG_FS
extern void warn_hash_report(const char *file, int line, const char *format);
#else
define warn_hash_report(a, b, c) do {} while (0)
#endif

#endif
