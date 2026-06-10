#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <pthread.h>
#include <stdbool.h>

typedef struct task {
    void (*handler)(void *arg);
    void *arg;
    struct task *next;
} task_t;

typedef struct {
    pthread_t      *threads;
    task_t         *task_queue;
    task_t         *queue_tail;
    pthread_mutex_t queue_lock;
    pthread_cond_t  queue_cond;
    pthread_cond_t  queue_empty_cond;
    int             thread_num;
    int             queue_size;
    int             shutdown;
} threadpool_t;

threadpool_t *threadpool_create(int thread_num);
void threadpool_destroy(threadpool_t *pool);
int  threadpool_add_task(threadpool_t *pool, void (*handler)(void *), void *arg);

#endif
