#!/bin/bash
make CC=clang defconfig && make CC=clang -j32
python ./scripts/clang-tools/gen_compile_commands.py
