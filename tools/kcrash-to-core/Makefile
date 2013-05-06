CFLAGS=-g -O0

kcrash-to-core: fixed.lex.yy.c Makefile
	cc $(CFLAGS) fixed.lex.yy.c -o kcrash-to-core -lfl

fixed.lex.yy.c: lex.yy.c Makefile
	# restore original file name changed by workaround
	sed 's/fixed-kcrash-to-core.l/kcrash-to-core.l/' < lex.yy.c > \
		fixed.lex.yy.c

fixed-kcrash-to-core.l: kcrash-to-core.l Makefile
	# work around off-by-one error in lex line numbers
	awk '/resetline/ \
	    { printf("#line %d \"kcrash-to-core.l\"\n", NR+1); next; } \
	    // {print;}' \
	< kcrash-to-core.l > fixed-kcrash-to-core.l

lex.yy.c: fixed-kcrash-to-core.l Makefile
	flex $<
