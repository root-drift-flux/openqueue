#include <openqueue.h>

int main()
{
    struct openqueue *queue = nullptr;
    if (oq_create(7, &queue) != OQ_OK) {
        return 1;
    }

    static int values[8] = { 3, 4, 5, 6, 7, 8, 9, 10 };
    void *out = nullptr;
    bool failed = oq_capacity(queue) != 8;
    for (int i = 0; i < 8 && !failed; i++) {
        if (oq_try_push(queue, &values[i]) != OQ_OK) {
            failed = true;
        }
    }
    if (!failed && oq_try_push(queue, &values[0]) != OQ_FULL) {
        failed = true;
    }
    for (int i = 0; i < 8 && !failed; i++) {
        if (oq_try_pop(queue, &out) != OQ_OK || out != &values[i]) {
            failed = true;
        }
    }
    if (!failed && oq_try_pop(queue, &out) != OQ_EMPTY) {
        failed = true;
    }
    oq_destroy(queue);
    return failed ? 1 : 0;
}
