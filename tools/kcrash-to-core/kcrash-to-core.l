/* Copyright (c) 2013 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Reads a kernel log with a panic and produces a core file with that stack.
 */

%{

/* All header files are here for simplicity. */
#include <elf.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/user.h>

/* Declarations used in rule actions. */
uint64_t rsp;
uint64_t rbp;
uint64_t rip;
int stack_index;

struct user_fpregs_struct fpregs;

void add_to_stack(const char *text);
void set_reg(uint64_t *reg);

%}

D       [0-9]
XD      [0-9a-f]
TSTAMP  \[\ *{D}+\.{D}+\]
PREFIX  {TSTAMP}

%x STACK RSP RBP RIP

%%

{PREFIX}" RIP: "{XD}{4}":[<"    BEGIN(RIP);
<RIP>{XD}+                      set_reg(&rip); BEGIN(0);
{PREFIX}" RSP: "{XD}{4}":"      BEGIN(RSP);
<RSP>{XD}+                      set_reg(&rsp); BEGIN(0);
{PREFIX}" RBP: "                BEGIN(RBP);
<RBP>{XD}+                      set_reg(&rbp); BEGIN(0);
{PREFIX}" Stack:"		BEGIN(STACK); stack_index = 0;
<STACK>{PREFIX}" "		/* ignore */
<STACK>" "{XD}+			add_to_stack(yytext + 1);
<STACK>\n			/* ignore */
<STACK>{PREFIX}" Call Trace:"	BEGIN(0);
.|\n				/* ignore */

%%
resetline (workaround for broken line numbering)

typedef struct user_regs_struct user_regs_struct;

#if __WORDSIZE == 64
#define ELF_CLASS ELFCLASS64
#define WORD_SIZE 64
#else
#define ELF_CLASS ELFCLASS32
#define WORD_SIZE 32
#endif

#define DEFINE_ELF_TYPE(type) DEFINE_ELF_TYPE_2(type, WORD_SIZE)
#define DEFINE_ELF_TYPE_2(type, ws) DEFINE_ELF_TYPE_3(type, ws)
#define DEFINE_ELF_TYPE_3(type, ws) typedef Elf ## ws ## _ ## type type
  DEFINE_ELF_TYPE(Addr);
  DEFINE_ELF_TYPE(Ehdr);
  DEFINE_ELF_TYPE(Nhdr);
  DEFINE_ELF_TYPE(Phdr);
  DEFINE_ELF_TYPE(Shdr);
  DEFINE_ELF_TYPE(Half);
  DEFINE_ELF_TYPE(Off);
  DEFINE_ELF_TYPE(Word);

#if defined(__x86_64__)
#define ELF_ARCH  EM_X86_64
#elif defined(__i386__)
#define ELF_ARCH  EM_386
#elif defined(__arm__)
#define ELF_ARCH  EM_ARM
#endif

const char *program_name;

#define STACK_SIZE 8192  /* XXX this won't be true forever */

#define STACK_SIZE_64 (STACK_SIZE >> 3)  /* size in 64-bit words */
uint64_t stack[STACK_SIZE_64];

#define OUTPUT(obj) output(&obj, sizeof(obj))
#define OUTPUT_STRING(string) do {			\
		static const char _s[] = string;	\
		output(_s, sizeof(_s) - 1);		\
	} while (0)

typedef struct elf_timeval {    /* Time value with microsecond resolution    */
	long tv_sec;            /* Seconds                                   */
	long tv_usec;           /* Microseconds                              */
} elf_timeval;

typedef struct elf_siginfo {    /* Information about signal (unused)         */
	int32_t si_signo;       /* Signal number                             */
	int32_t si_code;        /* Extra code                                */
	int32_t si_errno;       /* Errno                                     */
} elf_siginfo;

typedef struct prstatus {           /* Info about thread; includes CPU reg   */
	elf_siginfo    pr_info;     /* Info associated with signal           */
	uint16_t       pr_cursig;   /* Current signal                        */
	unsigned long  pr_sigpend;  /* Set of pending signals                */
	unsigned long  pr_sighold;  /* Set of held signals                   */
	pid_t          pr_pid;      /* Process ID                            */
	pid_t          pr_ppid;     /* Parent's process ID                   */
	pid_t          pr_pgrp;     /* Group ID                              */
	pid_t          pr_sid;      /* Session ID                            */
	elf_timeval    pr_utime;    /* User time                             */
	elf_timeval    pr_stime;    /* System time                           */
	elf_timeval    pr_cutime;   /* Cumulative user time                  */
	elf_timeval    pr_cstime;   /* Cumulative system time                */
	user_regs_struct pr_reg;    /* CPU registers                         */
	uint32_t       pr_fpvalid;  /* True if math co-processor being used  */
} prstatus;

typedef struct prpsinfo {		/* Information about process         */
	unsigned char  pr_state;	/* Numeric process state             */
	char           pr_sname;	/* Char for pr_state                 */
	unsigned char  pr_zomb;		/* Zombie                            */
	signed char    pr_nice;		/* Nice val                          */
	unsigned long  pr_flag;		/* Flags                             */
#if defined(__x86_64__)
	uint32_t       pr_uid;		/* User ID                           */
	uint32_t       pr_gid;		/* Group ID                          */
#else
	uint16_t       pr_uid;		/* User ID                           */
	uint16_t       pr_gid;		/* Group ID                          */
#endif
	pid_t          pr_pid;		/* Process ID                        */
	pid_t          pr_ppid;		/* Parent's process ID               */
	pid_t          pr_pgrp;		/* Group ID                          */
	pid_t          pr_sid;		/* Session ID                        */
	char           pr_fname[16];	/* Filename of executable            */
	char           pr_psargs[80];	/* Initial part of arg list          */
} prpsinfo;

struct user_regs_struct regs;
static char zero_page[4096];

static void fatal(const char *format, ...)
{
	va_list ap;
	va_start(ap, format);
	fprintf(stderr, "%s: ", program_name);
	vfprintf(stderr, format, ap);
	exit(1);
}

uint64_t hex_string_to_u64(const char *text)
{
	char *endptr;
	uint64_t value = strtoul(text, &endptr, 16);
	if (*endptr != '\0')
		fatal("internal scanner error: text: %s\n", text);
	return value;
}

void set_reg(uint64_t *reg)
{
	*reg = hex_string_to_u64(yytext);
}

void add_to_stack(const char *text)
{
	stack[stack_index] = hex_string_to_u64(text);
	stack_index += 1;
}

void output(const void *obj, int size)
{
	if (!fwrite(obj, size, 1, stdout))
		fatal("output: %s", strerror(errno));
}

/* Returns non-zero for little-endian CPUs.
 */
static inline int IsLittleEndian()
{
	int probe = 1;
	return *(char *)&probe;
}

void dump(void)
{
	// Write the ELF header. The file will look like:
	//   ELF header
	//   Phdr for the PT_NOTE
	//   Phdr for each of the thread stacks
	//   PT_NOTE
	//   each of the thread stacks
	Ehdr ehdr;
	memset(&ehdr, 0, sizeof(Ehdr));
	ehdr.e_ident[0] = ELFMAG0;
	ehdr.e_ident[1] = ELFMAG1;
	ehdr.e_ident[2] = ELFMAG2;
	ehdr.e_ident[3] = ELFMAG3;
	ehdr.e_ident[4] = ELF_CLASS;
	ehdr.e_ident[5] = IsLittleEndian() ? ELFDATA2LSB : ELFDATA2MSB;
	ehdr.e_ident[6] = EV_CURRENT;
	ehdr.e_type     = ET_CORE;
	ehdr.e_machine  = ELF_ARCH;
	ehdr.e_version  = EV_CURRENT;
	ehdr.e_phoff    = sizeof(Ehdr);
	ehdr.e_ehsize   = sizeof(Ehdr);
	ehdr.e_phentsize= sizeof(Phdr);
	ehdr.e_phnum    = 1 +                 // PT_NOTE
		1;                  // one mapping for one thread
	ehdr.e_shentsize= sizeof(Shdr);
	OUTPUT(ehdr);

	int n_threads = 1;
	size_t offset = sizeof(Ehdr) + ehdr.e_phnum * sizeof(Phdr);
	size_t filesz =
		sizeof(Nhdr) + 8 + sizeof(prpsinfo) +
		// sizeof(Nhdr) + 8 + sizeof(user) +
		// sizeof(Nhdr) + 8 + auxv_length +
		n_threads *
		(sizeof(Nhdr) + 8 + sizeof(prstatus)
#if defined(__i386__) || defined(__x86_64__)
		 + sizeof(Nhdr) + 8 + sizeof(struct user_fpregs_struct)
#endif
#if defined(__i386__)
		 + sizeof(Nhdr) + 8 + sizeof(struct user_fpxregs_struct)
#endif
		);

	Phdr phdr;
	memset(&phdr, 0, sizeof(Phdr));
	phdr.p_type = PT_NOTE;
	phdr.p_offset = offset;
	phdr.p_filesz = filesz;
	OUTPUT(phdr);

	phdr.p_type = PT_LOAD;
	phdr.p_align = 4096;
	size_t note_align = phdr.p_align - ((offset+filesz) % phdr.p_align);
	if (note_align == phdr.p_align)
		note_align = 0;
	offset += note_align;
	/* Permissions */
	phdr.p_flags = PF_R;

	/* The stack grows down, so RSP is the lowest valid address */
	offset += filesz;
	filesz = stack_index * sizeof(uint64_t);
	phdr.p_vaddr = rsp;
	phdr.p_memsz = filesz;
	phdr.p_filesz = filesz;
	phdr.p_offset = offset;
	OUTPUT(phdr);

	Nhdr nhdr;
	prpsinfo prps;
	memset(&nhdr, 0, sizeof(nhdr));
	nhdr.n_namesz = 5;
	nhdr.n_descsz = sizeof(prpsinfo);
	nhdr.n_type = NT_PRPSINFO;
	memset(&prps, 0, sizeof(prps));
	OUTPUT(nhdr);
	OUTPUT_STRING("CORE\0\0\0\0");
	OUTPUT(prps);
#if 0
	nhdr.n_descsz = auxv_length;
	nhdr.n_type = NT_AUXV;
	OUTPUT(nhdr);
	OUTPUT_STRING("CORE\0\0\0\0");
	output(&auxv, auxv_length);
#endif

	struct prstatus pr;
	memset(&pr, 0, sizeof(pr));

	int signal = 0;  /* meaningless for kernel */

	pr.pr_info.si_signo = signal;
	pr.pr_cursig = signal;
	pr.pr_pid = 0;
	pr.pr_reg.rip = rip;
	pr.pr_reg.rsp = rsp;
	pr.pr_reg.rbp = rbp;

	memset(&nhdr, 0, sizeof(nhdr));
	nhdr.n_namesz = 5;
	nhdr.n_descsz = sizeof(struct prstatus);
	nhdr.n_type = NT_PRSTATUS;
	OUTPUT(nhdr);
	OUTPUT_STRING("CORE\0\0\0\0");
	OUTPUT(pr);

#if defined(__i386__) || defined(__x86_64__)
	struct user_fpregs_struct fpregs;
	memset(&fpregs, 0, sizeof(fpregs));
	nhdr.n_descsz = sizeof(fpregs);
	nhdr.n_type = NT_FPREGSET;
	OUTPUT(nhdr);
	OUTPUT_STRING("CORE\0\0\0\0");
	OUTPUT(fpregs);
#endif

#if defined(__i386__)
	struct user_fpxregs_struct fpxregs;
	memset(&fpxregs, 0, sizeof(fpxregs));
	nhdr.n_descsz = sizeof(user_fpxregs_struct);
	nhdr.n_type = NT_PRXFPREG;
	OUTPUT(nhdr);
	OUTPUT_STRING("LINUX\0\0\0");
	OUTPUT(fpxregs);
#endif

	if (note_align) {
		output(zero_page, note_align);
	}

	/* Mappings */
	output(stack, stack_index * 8);
}


int main(int argc, char **argv)
{
	program_name = argv[0];
        stack_index = 0;
	yylex();
	dump();
}
