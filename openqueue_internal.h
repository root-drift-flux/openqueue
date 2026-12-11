#ifndef OPENQUEUE_INTERNAL_H
#define OPENQUEUE_INTERNAL_H

#include "openqueue.h"

#ifdef OPENQUEUE_TESTING
void oq_test_fail_allocation_after(size_t successful_allocations);
void oq_test_allow_all_allocations(void);
void oq_test_set_counters(struct openqueue *queue, size_t head, size_t tail);
void *oq_test_slot(const struct openqueue *queue, size_t index);
#endif /* OPENQUEUE_TESTING */

#endif
