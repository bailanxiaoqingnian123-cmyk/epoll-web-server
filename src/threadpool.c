#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "threadpool.h"

static void *worker_loop(void *arg)
{
    threadpool_t *pool = (threadpool_t *)arg;
    while (1) {
        pthread_mutex_lock(&pool->lock);
        while (pool->count == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->cond, &pool->lock);
        }
        if (pool->shutdown == 1) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }
        task_t task = pool->queue[pool->head];
        pool->head = (pool->head + 1) % TASK_QUEUE_SIZE;
        pool->count--;
        pthread_mutex_unlock(&pool->lock);
        task.func(task.arg);
    }
    return NULL;
}

/* 创建线程池
 * thread_num : 工作线程数量
 * 成功返回线程池指针，失败返回 NULL
 */
 threadpool_t *threadpool_create(int thread_num)
 {
    int i = 0;

    threadpool_t *pool = (threadpool_t *)malloc(sizeof(threadpool_t));
    if (pool == NULL) {
        return NULL;
    }
    if (pthread_mutex_init(&pool->lock, NULL) != 0) {
        free(pool);
        return NULL;
    }
    if (pthread_cond_init(&pool->cond, NULL) != 0) {
        pthread_mutex_destroy(&pool->lock);
        free(pool);
        return NULL;
    }
    pool->threads = (pthread_t *)malloc(sizeof(pthread_t) * thread_num);
    if (pool->threads == NULL) {
        pthread_cond_destroy(&pool->cond);
        pthread_mutex_destroy(&pool->lock);
        free(pool);
        return NULL;
    }

    for (i = 0; i < thread_num; i++) {
        if (pthread_create(&pool->threads[i], NULL, worker_loop, (void *)pool) != 0) {
            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);
            }
            pthread_cond_destroy(&pool->cond);
            pthread_mutex_destroy(&pool->lock);
            free(pool->threads);
            free(pool);
            return NULL;
        }
    }
    pool->thread_count = thread_num;
    pool->head = 0;
    pool->tail = 0;
    pool->count = 0;
    pool->shutdown = 0;
    return pool;
 }

 /* 销毁线程池（等待所有任务执行完，回收所有线程） */
 void threadpool_destroy(threadpool_t *pool)
 {
    int i = 0;

    if (pool == NULL) {
        return;
    }

    pthread_mutex_lock(&pool->lock);
    pool->shutdown = 1;
    pthread_mutex_unlock(&pool->lock);
    pthread_cond_broadcast(&pool->cond);
    for (i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }
    free(pool->threads);
    pthread_mutex_destroy(&pool->lock);
    pthread_cond_destroy(&pool->cond);
    free(pool);
 }
 
 /* 往线程池里扔一个任务
  * func : 任务函数指针
  * arg  : 传给任务函数的参数
  * 成功返回 0，失败返回 -1
  */
 int threadpool_add_task(threadpool_t *pool, task_func_t func, void *arg)
 {
    if (pool == NULL || func == NULL) {
        return -1;
    }
    pthread_mutex_lock(&pool->lock);
    if (pool->shutdown || pool->count >= TASK_QUEUE_SIZE) {
        pthread_mutex_unlock(&pool->lock);
        return -1;
    }

    pool->queue[pool->tail].func = func;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % TASK_QUEUE_SIZE;
    pool->count++;
    pthread_cond_signal(&pool->cond);
    pthread_mutex_unlock(&pool->lock);
    return 0;
 }



