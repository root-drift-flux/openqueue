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
STRESS_TARGET = stress_openqueue

all: $(LIB_TARGET)

$(LIB_TARGET): $(LIB_OBJS)
	$(AR) rcs $@ $^

openqueue.o: openqueue.c openqueue.h openqueue_atomic.h openqueue_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -c -o $@ $<

$(TEST_TARGET): tests/test_openqueue.c openqueue.c openqueue.h \
		openqueue_atomic.h openqueue_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -DOPENQUEUE_TESTING -I. \
		tests/test_openqueue.c openqueue.c -o $@

$(STRESS_TARGET): $(LIB_TARGET) tests/stress_openqueue.c platform_thread.c \
		platform_thread.h openqueue.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. \
		tests/stress_openqueue.c platform_thread.c $(LIB_TARGET) -o $@ \
		$(LDFLAGS) $(THREAD_FLAGS) $(LDLIBS)

test: $(TEST_TARGET)
	./$(TEST_TARGET)

stress: $(STRESS_TARGET)
	./$(STRESS_TARGET) $(STRESS_ARGS)

memcheck: $(TEST_TARGET)
	valgrind --leak-check=full --error-exitcode=1 ./$(TEST_TARGET)

werror:
	$(MAKE) clean
	$(MAKE) WERROR=1 all test $(STRESS_TARGET)

clean:
	rm -f $(LIB_TARGET) $(LIB_OBJS) $(TEST_TARGET) $(STRESS_TARGET)

.PHONY: all test stress memcheck werror clean
