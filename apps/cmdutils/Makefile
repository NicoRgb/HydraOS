ROOT ?= ./
CC := x86_64-elf-gcc
CFLAGS := -g -ffreestanding -O0 -nostdlib -fpic -static -nostartfiles
LIBS := $(ROOT)/lib/libc_ext.a $(ROOT)/lib/libhydra.a $(ROOT)/lib/libc.a
INCLUDES := -I $(ROOT)/include

PROGRAMS := build/echo build/ls

.PHONY: all clean
all: $(PROGRAMS)

build/echo: echo/echo.c linker.ld $(LIBS)
	@mkdir -p build
	$(CC) $(CFLAGS) -T linker.ld -o $@ echo/echo.c -Wl,--start-group $(LIBS) -Wl,--end-group $(INCLUDES)

build/ls: ls/ls.c linker.ld $(LIBS)
	@mkdir -p build
	$(CC) $(CFLAGS) -T linker.ld -o $@ ls/ls.c -Wl,--start-group $(LIBS) -Wl,--end-group $(INCLUDES)

clean:
	rm -rf build
