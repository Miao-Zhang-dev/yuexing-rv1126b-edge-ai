#include "ringbuf.h"
#include <stdio.h>
#include <unistd.h>

int main(void) 
{
    ringbuf_t rb;
    ringbuf_init(&rb);

    env_data_t send = {time(NULL), 25.0, 60.0, 300.0, 0};
    ringbuf_push(&rb, &send);
    printf("Pushed: temp=%.1f\n", send.temperature);

    env_data_t recv;
    ringbuf_pop(&rb, &recv);
    printf("Popped: temp=%.1f, time=%ld\n", recv.temperature, recv.timestamp);

    ringbuf_destroy(&rb);
    return 0;
}