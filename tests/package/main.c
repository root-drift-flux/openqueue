#include <openqueue.h>

int main(void)
{
    struct openqueue *queue = 0;
    if (oq_create(4, &queue) != OQ_OK) {
        return 1;
    }

    int first = 1;
    int second = 2;
    void *out = 0;
    int failed = oq_capacity(queue) != 4 ||
                 oq_try_push(queue, &first) != OQ_OK ||
                 oq_try_push(queue, &second) != OQ_OK || oq_size(queue) != 2 ||
                 oq_try_pop(queue, &out) != OQ_OK || out != &first ||
                 oq_try_pop(queue, &out) != OQ_OK || out != &second ||
                 oq_try_pop(queue, &out) != OQ_EMPTY || oq_size(queue) != 0;
    oq_destroy(queue);
    return failed;
}
