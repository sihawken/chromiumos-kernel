# Copyright (c) 2013 The Chromium OS Authors. All rights reserved.
# Use of this source code is governed by the GNU General Public License v2.

PROG=kcrash-to-core
CFLAGS=-g -O0
LIBS=-lfl

kcrash-to-core: fixed.lex.yy.c Makefile
	cc $(CFLAGS) fixed.lex.yy.c -o $(PROG) $(LIBS)

# Restore original file name changed by workaround.
fixed.lex.yy.c: lex.yy.c Makefile
	sed 's/fixed-$(PROG).l/$(PROG).l/' < lex.yy.c > \
		fixed.lex.yy.c

# Workaround for off-by-one error in lex line numbers.
fixed-$(PROG).l: $(PROG).l Makefile
	awk '/resetline/ \
	    { printf("#line %d \"$(PROG).l\"\n", NR+1); next; } \
	    // {print;}' \
	< $(PROG).l > fixed-$(PROG).l

lex.yy.c: fixed-$(PROG).l Makefile
	flex $<
