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
TEST_TARGET = test_openqueue

all: $(LIB_TARGET)

$(LIB_TARGET): $(LIB_OBJS)
	$(AR) rcs $@ $^

openqueue.o: openqueue.c openqueue.h openqueue_atomic.h openqueue_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -c -o $@ $<

$(TEST_TARGET): tests/test_openqueue.c openqueue.c openqueue.h \
		openqueue_atomic.h openqueue_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -DOPENQUEUE_TESTING -I. \
		tests/test_openqueue.c openqueue.c -o $@

test: $(TEST_TARGET)
	./$(TEST_TARGET)

memcheck: $(TEST_TARGET)
	valgrind --leak-check=full --error-exitcode=1 ./$(TEST_TARGET)

werror:
	$(MAKE) clean
	$(MAKE) WERROR=1 all test

clean:
	rm -f $(LIB_TARGET) $(LIB_OBJS) $(TEST_TARGET)

.PHONY: all test memcheck werror clean
