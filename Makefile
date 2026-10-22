CC ?= gcc
AR ?= ar
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -g
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=
THREAD_FLAGS ?= -pthread
WERROR ?= 0

ifeq ($(WERROR),1)
WERROR_FLAGS = -Werror
else
WERROR_FLAGS =
endif

LIB_TARGET = libopenqueue.a
LIB_OBJS = openqueue.o

all: $(LIB_TARGET)

$(LIB_TARGET): $(LIB_OBJS)
	$(AR) rcs $@ $^

openqueue.o: openqueue.c openqueue.h openqueue_atomic.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -c -o $@ $<

werror:
	$(MAKE) clean
	$(MAKE) WERROR=1 all

clean:
	rm -f $(LIB_TARGET) $(LIB_OBJS)

.PHONY: all clean werror
