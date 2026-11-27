#include <stdio.h>
#include "openqueue.h"

int main(void)
{
    struct openqueue *queue = NULL;
    if (oq_create(3, &queue) != OQ_OK) {
        return 1;
    }

    int first = 1;
    int second = 2;
    if (oq_try_push(queue, &first) != OQ_OK ||
        oq_try_push(queue, &second) != OQ_OK) {
        oq_destroy(queue);
        return 1;
    }

    void *item = NULL;
    while (oq_try_pop(queue, &item) == OQ_OK) {
        printf("%d\n", *(int *)item);
    }

    oq_destroy(queue);
    return 0;
}
