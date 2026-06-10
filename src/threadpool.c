#include "threadpool.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void *thread_worker(void *arg) {
    threadpool_t *pool = (threadpool_t *)arg;
    while (1) {
        pthread_mutex_lock(&pool->queue_lock);
        while (pool->queue_size == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->queue_cond, &pool->queue_lock);
        }
        if (pool->shutdown) {
            pthread_mutex_unlock(&pool->queue_lock);
            break;
        }
        task_t *task = pool->task_queue;
        pool->task_queue = task->next;
        pool->queue_size--;
        pthread_mutex_unlock(&pool->queue_lock);

        task->handler(task->arg);
        free(task);
    }
    return NULL;
}

threadpool_t *threadpool_create(int thread_num) {
    if (thread_num <= 0) thread_num = 4;

    threadpool_t *pool = calloc(1, sizeof(threadpool_t));
    if (!pool) return NULL;

    pool->threads = calloc((size_t)thread_num, sizeof(pthread_t));
    if (!pool->threads) {
        free(pool);
        return NULL;
    }

    pool->thread_num  = thread_num;
    pool->shutdown    = 0;
    pool->task_queue  = NULL;
    pool->queue_tail  = NULL;
    pool->queue_size  = 0;
    pthread_mutex_init(&pool->queue_lock, NULL);
    pthread_cond_init(&pool->queue_cond, NULL);

    for (int i = 0; i < thread_num; i++) {
        if (pthread_create(&pool->threads[i], NULL, thread_worker, pool) != 0) {
            LOGE("Failed to create thread %d", i);
            pool->shutdown = 1;
            pthread_cond_broadcast(&pool->queue_cond);
            for (int j = 0; j < i; j++) pthread_join(pool->threads[j], NULL);
            pthread_mutex_destroy(&pool->queue_lock);
            pthread_cond_destroy(&pool->queue_cond);
            free(pool->threads);
            free(pool);
            return NULL;
        }
    }
    LOGI("Thread pool created with %d threads", thread_num);
    return pool;
}

int threadpool_add_task(threadpool_t *pool, void (*handler)(void *), void *arg) {
    if (!pool || !handler || pool->shutdown) return -1;

    task_t *task = malloc(sizeof(task_t));
    if (!task) return -1;
    task->handler = handler;
    task->arg     = arg;
    task->next    = NULL;

    pthread_mutex_lock(&pool->queue_lock);
    if (pool->queue_tail) {
        pool->queue_tail->next = task;
        pool->queue_tail = task;
    } else {
        pool->task_queue = task;
        pool->queue_tail = task;
    }
    pool->queue_size++;
    pthread_cond_signal(&pool->queue_cond);
    pthread_mutex_unlock(&pool->queue_lock);
    return 0;
}

void threadpool_destroy(threadpool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->queue_lock);
    pool->shutdown = 1;
    pthread_cond_broadcast(&pool->queue_cond);
    pthread_mutex_unlock(&pool->queue_lock);

    for (int i = 0; i < pool->thread_num; i++) {
        pthread_join(pool->threads[i], NULL);
    }
    pthread_mutex_destroy(&pool->queue_lock);
    pthread_cond_destroy(&pool->queue_cond);

    while (pool->task_queue) {
        task_t *t = pool->task_queue;
        pool->task_queue = t->next;
        free(t);
    }
    free(pool->threads);
    free(pool);
}
