#!/bin/bash
#
# Copyright (C) 2012 Google, Inc.
#
# Run bitfix tests in bitfix-test.c

set -e
set -x

MY_DIR=$(dirname "$0")

# Take out any inclues...
sed 's/^\#include.*//' ${MY_DIR}/bitfix-snow.c > ${MY_DIR}/bitfix-snow.inc

# Compile
gcc -O3 -Wall -Werror -I ${MY_DIR}/include/mach \
	${MY_DIR}/bitfix-test.c \
	-o ${MY_DIR}/bitfix-test

# Run
time ${MY_DIR}/bitfix-test ${MY_DIR}/bitfix-mem

# Delete temp files
rm ${MY_DIR}/bitfix-test
rm ${MY_DIR}/bitfix-mem
rm ${MY_DIR}/bitfix-snow.inc
