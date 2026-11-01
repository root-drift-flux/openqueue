CC ?= gcc
AR ?= ar
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -g
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=
THREAD_FLAGS ?= -pthread
CLANG_FORMAT ?= clang-format
CLANG_TIDY ?= clang-tidy
WERROR ?= 0

ifeq ($(WERROR),1)
WERROR_FLAGS = -Werror
else
WERROR_FLAGS =
endif

FORMAT_SOURCES = openqueue.c openqueue.h openqueue_atomic.h \
	openqueue_internal.h platform_thread.c platform_thread.h \
	tests/test_openqueue.c tests/stress_openqueue.c \
	fuzz/fuzz_openqueue.c bench/bench_openqueue.c \
	tests/package/main.c tests/package/main.cpp examples/basic.c

LIB_TARGET = libopenqueue.a
LIB_OBJS = openqueue.o
TEST_TARGET = test_openqueue
STRESS_TARGET = stress_openqueue
BENCH_TARGET = bench_openqueue
BENCH_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2 -g
BENCH_RUNS ?= 5
FUZZ_CC ?= clang
FUZZ_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -g -O1 \
	-fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer
FUZZ_TIME ?= 5
FUZZ_BUILD_CORPUS ?= .fuzz-corpus
TSAN_CC ?= gcc
TSAN_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O1 -g \
	-fsanitize=thread -fno-omit-frame-pointer
TSAN_BUILD_DIR ?= .tsan-build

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

$(BENCH_TARGET): bench/bench_openqueue.c openqueue.c openqueue.h \
		openqueue_atomic.h platform_thread.c platform_thread.h
	$(CC) $(CPPFLAGS) $(BENCH_CFLAGS) $(WERROR_FLAGS) -I. \
		bench/bench_openqueue.c openqueue.c platform_thread.c -o $@ \
		$(LDFLAGS) $(THREAD_FLAGS) $(LDLIBS)

test: $(TEST_TARGET)
	./$(TEST_TARGET)

stress: $(STRESS_TARGET)
	./$(STRESS_TARGET) $(STRESS_ARGS)

bench: $(BENCH_TARGET)
	./$(BENCH_TARGET) $(BENCH_RUNS)

fuzz:
	rm -rf $(FUZZ_BUILD_CORPUS)
	mkdir -p $(FUZZ_BUILD_CORPUS)
	cp fuzz/corpus/* $(FUZZ_BUILD_CORPUS)/
	$(FUZZ_CC) $(CPPFLAGS) $(FUZZ_CFLAGS) $(WERROR_FLAGS) -I. \
		fuzz/fuzz_openqueue.c openqueue.c -o fuzz_openqueue
	./fuzz_openqueue $(FUZZ_BUILD_CORPUS) -max_total_time=$(FUZZ_TIME) \
		-artifact_prefix=$(FUZZ_BUILD_CORPUS)/

memcheck: $(TEST_TARGET)
	valgrind --leak-check=full --error-exitcode=1 ./$(TEST_TARGET)

# Best-effort only. Helgrind reports races inside musl libc and on C11 atomics
# on this machine (see docs/TESTING.md). Its output is not a pass/fail signal,
# so the exit status is not checked.
helgrind: $(STRESS_TARGET)
	-valgrind --tool=helgrind ./$(STRESS_TARGET) 0x9e3779b9 20000

# ThreadSanitizer build of the threaded stress harness. TSAN_CC defaults to GCC
# because Clang's TSan runtime segfaults on the local musl system. CI uses
# Ubuntu Clang and never combines this target with ASan.
tsan:
	rm -rf $(TSAN_BUILD_DIR)
	mkdir -p $(TSAN_BUILD_DIR)
	$(TSAN_CC) $(CPPFLAGS) $(TSAN_CFLAGS) -I. \
		tests/stress_openqueue.c platform_thread.c openqueue.c \
		-o $(TSAN_BUILD_DIR)/stress_openqueue_tsan -pthread
	$(TSAN_BUILD_DIR)/stress_openqueue_tsan 0x9e3779b9 100000
	rm -rf $(TSAN_BUILD_DIR)

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined" \
		LDFLAGS="-fsanitize=address,undefined" test stress
	$(MAKE) clean

format:
	$(CLANG_FORMAT) -i $(FORMAT_SOURCES)

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_SOURCES)

tidy:
	$(CLANG_TIDY) -quiet openqueue.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet platform_thread.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/test_openqueue.c -- $(CPPFLAGS) $(CFLAGS) \
		-DOPENQUEUE_TESTING -I.
	$(CLANG_TIDY) -quiet tests/stress_openqueue.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet fuzz/fuzz_openqueue.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet bench/bench_openqueue.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/package/main.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/package/main.cpp -- -std=c++11 -I.

werror:
	$(MAKE) clean
	$(MAKE) WERROR=1 all test $(STRESS_TARGET) $(BENCH_TARGET)

clean:
	rm -f $(LIB_TARGET) $(LIB_OBJS) $(TEST_TARGET) $(STRESS_TARGET) \
		$(BENCH_TARGET) fuzz_openqueue crash-* leak-* timeout-* oom-*
	rm -rf $(FUZZ_BUILD_CORPUS) $(TSAN_BUILD_DIR)

.PHONY: all test stress bench fuzz memcheck helgrind tsan sanitize format \
	format-check tidy werror clean
