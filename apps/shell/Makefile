ROOT ?= ./

build/shell: shell.c src/lexer.c src/parser.c $(ROOT)/lib/libc.a $(ROOT)/lib/libc_ext.a $(ROOT)/lib/libhydra.a
	mkdir -p build

	x86_64-elf-gcc -g -T ./linker.ld -o $@ -ffreestanding -O0 -nostdlib -fpic -g shell.c src/lexer.c src/parser.c $(ROOT)/lib/libc.a $(ROOT)/lib/libc_ext.a $(ROOT)/lib/libhydra.a -I include -I $(ROOT)/include -I ../../libs/libc_ext/include -static -nostartfiles

.PHONY: all
all: build/shell
