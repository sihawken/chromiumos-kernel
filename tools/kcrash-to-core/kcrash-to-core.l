/* Copyright (c) 2013 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by the GNU General Public License v2.
 *
 * Reads a kernel log with a panic and produces a core file with that stack.
 *
 * TODO(semenzato):
 *
 * - Architecture needs to be abstracted out, need to add at least 386 and ARM.
 * - Discover architecture automatically with an additional pass on the log.
 */

%{

#include <elf.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/procfs.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>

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
{PREFIX}" Stack:"               BEGIN(STACK); stack_index = 0;
<STACK>{PREFIX}" "              /* ignore */
<STACK>" "{XD}+                 add_to_stack(yytext + 1);
<STACK>\n                       /* ignore */
<STACK>{PREFIX}" Call Trace:"   BEGIN(0);
.|\n                            /* ignore */

%%
resetline (workaround for broken line numbering)

const char *program_name;

#define STACK_SIZE 8192  /* XXX this won't be true forever */

#define STACK_SIZE_64 (STACK_SIZE >> 3)  /* size in 64-bit words */
uint64_t stack[STACK_SIZE_64];

#define OUTPUT_STRUCT(obj) output(&obj, sizeof(obj))
#define OUTPUT_STRING(string) do {			\
		static const char _s[] = string;	\
		output(_s, sizeof(_s) - 1);		\
	} while (0)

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

void output(int fd, const void *obj, int size, int offset)
{
	int written;

	if (lseek(fd, offset, SEEK_SET) < 0)
		fatal("lseek: %s\n", strerror(errno));
	while (size > 0) {
		written = write(fd, obj, size);
		if (written < 0 && errno != EINTR)
			fatal("write: %s\n", strerror, errno);
		size -= written;
		obj += written;
	}
}

/* Fills in the missing parts, performs consistency checks, and outputs all
 * pieces of the core file.
 */
void elf_output(int fd, Elf64_Ehdr *elf_header, Elf64_Phdr *program_headers,
		int n_program_headers, ...)
{
	va_list ap;
	va_start(ap, n_program_headers);
	int i;
	int size, offset;

	elf_header->e_ident[EI_MAG0]    = ELFMAG0;
	elf_header->e_ident[EI_MAG1]    = ELFMAG1;
	elf_header->e_ident[EI_MAG2]    = ELFMAG2;
	elf_header->e_ident[EI_MAG3]    = ELFMAG3;
	elf_header->e_ident[EI_CLASS]   = ELFCLASS64;
	elf_header->e_ident[EI_DATA]    = ELFDATA2LSB;
	elf_header->e_ident[EI_VERSION] = EV_CURRENT;

	elf_header->e_machine = EM_X86_64;  // or EM_386, or EM_ARM.

	elf_header->e_type = ET_CORE;
	elf_header->e_phoff = sizeof(*elf_header);
	elf_header->e_ehsize = sizeof(*elf_header);
	elf_header->e_phentsize = sizeof(*program_headers);
	elf_header->e_phnum = n_program_headers;

	output(fd, elf_header, sizeof(*elf_header), 0);

	/* Compute offsets of data sections for each program header. */
	offset = sizeof(*elf_header) +
		sizeof(*program_headers) * n_program_headers;

	for (i = 0; i < n_program_headers; i++) {
		int align = program_headers[i].p_align;
		if (align > 0) {
			offset += align - (offset % align);
		}
		program_headers[i].p_offset = offset;
		offset += program_headers[i].p_filesz;
	}

	/* Output headers and data. */
	output(fd, program_headers,
	       n_program_headers * sizeof(*program_headers),
	       elf_header->e_phoff);

	for (i = 0; i < n_program_headers; i++) {
		char *p = va_arg(ap, char *);
		size = program_headers[i].p_filesz;
		offset = program_headers[i].p_offset;
		output(fd, p, size, offset);
	}
}

void *add_note(void *buffer, int type, void *record, int record_size)
{
	Elf64_Nhdr *notes_header = (Elf64_Nhdr *) buffer;
	static const char core_string[8] = "CORE\0\0\0\0";
	notes_header->n_namesz = 5;
	notes_header->n_descsz = record_size;
	notes_header->n_type = type;
	memcpy(buffer, notes_header, sizeof(Elf64_Nhdr));
	buffer += sizeof(Elf64_Nhdr);
	memcpy(buffer, core_string, sizeof(core_string));
	buffer += sizeof(core_string);
	memcpy(buffer, record, record_size);
	buffer += record_size;
	return buffer;
}

void dump(const char *filename)
{
	int fd;
	Elf64_Ehdr *elf_header;
	Elf64_Phdr *program_headers;

	fd = open(filename, O_WRONLY | O_CREAT, 0777);
	if (fd < 0)
		fatal("%s: open: %s\n", filename, strerror(errno));

	elf_header = calloc(1, sizeof(*elf_header));
	if (elf_header == NULL)
		fatal("elf_header: out of memory\n");

	/* Layout of core file:
	 *
	 *    ==========
	 *    ELF header
	 *    ==========
	 *    Program Header 0 (PT_NOTE, for registers etc., see below)
	 *    Program Header 1 (PT_LOAD, for stack)
	 *    =========
	 *    Data for Program Header 0:
	 *      ----
	 *      Note Header for PRPSINFO (process info)
	 *      "CORE\0\0\0\0"
	 *      prpsinfo structure
	 *      ----
	 *      Note Header for PRSTATUS (includes GP registers)
	 *      "CORE\0\0\0\0"
	 *      prstatus structure
	 *      ----
	 *      Note Header for FPREGSET (FP registers)
	 *      "CORE\0\0\0\0"
	 *      fpregs structure
	 *    ======
	 *    Data for Program Header 1:
	 *      raw stack content
	 */

	/* Allocate one PT_NOTE and one PT_LOAD header. */
	const int n_program_headers = 2;
	program_headers = calloc(n_program_headers, sizeof(*program_headers));
	if (program_headers == NULL)
		fatal("program_headers: out of memory\n");

	/* The PT_NOTE section contains registers and other info and is made of
	 * several subsections, each prefixed by a note header.  We put these
	 * subsections in the notes_data array.
	 */
	program_headers[0].p_type = PT_NOTE;

	char notes_data[4096];
	void *data = notes_data;

	struct elf_prpsinfo prps;
	memset(&prps, 0, sizeof(prps));
	data = add_note(data, NT_PRPSINFO, &prps, sizeof(prps));

	struct elf_prstatus prstatus;
	memset(&prstatus, 0, sizeof(prstatus));
	int signal = 0;
	prstatus.pr_info.si_signo = signal;
	prstatus.pr_cursig = signal;
	prstatus.pr_pid = 0;
	((struct user_regs_struct *) &prstatus.pr_reg)->rip = rip;
	((struct user_regs_struct *) &prstatus.pr_reg)->rsp = rsp;
	((struct user_regs_struct *) &prstatus.pr_reg)->rbp = rbp;
	data = add_note(data, NT_PRSTATUS, &prstatus, sizeof(prstatus));

	struct user_fpregs_struct fpregs;
	memset(&fpregs, 0, sizeof(fpregs));
	/* TODO(semenzato): fill the FP registers. */
	data = add_note(data, NT_FPREGSET, &fpregs, sizeof(fpregs));

	program_headers[0].p_filesz = ((char *) data) - notes_data;

	/* Stack */
	program_headers[1].p_type = PT_LOAD;
	program_headers[1].p_align = 4096;
	program_headers[1].p_vaddr = rsp;
	program_headers[1].p_filesz = stack_index * sizeof(uint64_t);
	program_headers[1].p_memsz = stack_index * sizeof(uint64_t);

	elf_output(fd, elf_header,
		   program_headers, n_program_headers,
		   notes_data, stack);
}

int main(int argc, char **argv)
{
	program_name = argv[0];
	if (argc > 1)
		fatal("usage: %s < <kernel-log-with-panic>\n"
		      "Output goes to \"kcrash.core\"\n", program_name);
	stack_index = 0;
	yylex();
	if (stack_index == 0)
		fatal("input does not contain a crash dump (no stack)\n");
	dump("kcrash.core");
}
