/*
 * threadpool.c — 线程池实现
 *
 * 什么是线程池？
 *
 *   每次来一个 HTTP 请求都创建/销毁一个线程：
 *     create -> 处理请求 -> destroy
 *   这样开销很大（创建线程约 1MB 栈空间，销毁也有代价）。
 *
 *   线程池的思路：预先创建 N 个"工人线程"，反复从任务队列中取任务执行。
 *     - 有任务来：往队列里一扔，某个空闲的工人取走执行
 *     - 无任务来：工人线程阻塞在条件变量上，不消耗 CPU
 *
 * 生产者-消费者模型：
 *   生产者（主线程/IO 线程）：往队列 push 任务
 *   消费者（工作线程 N 个） ：从队列 pop 任务并执行
 *
 * 同步原语：
 *   pthread_mutex_t        ：保护队列的并发访问（生产者和消费者都要拿锁）
 *   pthread_cond_t         ：队列空时消费者等待；有新任务时生产者唤醒
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "threadpool.h"

/* ================================================================
 * worker_loop — 工作线程主循环
 *
 * 每个 worker 线程启动后执行此函数，永不返回（直到 shutdown）。
 *
 * @param arg  threadpool_create 创建时传入的 pool 指针
 * @return     线程结束时返回 NULL（shutdown 时从 pthread_join 收到）
 * ================================================================ */
static void *worker_loop(void *arg)
{
    threadpool_t *pool = (threadpool_t *)arg;

    /* 线程主循环：反复从队列中取任务执行 */
    while (1) {

        /* ----------------- 进入临界区 ----------------- */
        pthread_mutex_lock(&pool->lock);

        /* 等待条件：
         *   1. 队列里有任务（pool->count > 0）—— 直接处理
         *   2. 收到 shutdown 信号（pool->shutdown == 1）—— 退出线程
         *
         * pthread_cond_wait 自动做两件事（原子地）：
         *   ① 释放锁（让其他线程可以继续操作队列）
         *   ② 阻塞当前线程，等待条件变量
         *
         * 被唤醒时（条件满足或 spurious wakeup），pthread_cond_wait 会重新拿锁，
         * 然后返回。while 循环再次检查条件，防止虚假唤醒。
         *
         * 为什么用 while 而非 if？
         *   即使没有 pthread_cond_signal/lock_broadcast，也可能发生
         *   spurious wakeup（内核随机唤醒），while 保证了条件真实满足才继续。 */
        while (pool->count == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->cond, &pool->lock);
        }

        /* shutdown 标志被置 1，退出工作线程 */
        if (pool->shutdown == 1) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        /* ----------------- 取出一个任务 ----------------- */
        /* 环形队列：head 是取任务的位置，tail 是放任务的位置。
         * 队列满时 tail 追上 head，队列空时 head == tail。
         * 用 count 字段显式记录元素个数，比 head == tail 更清晰。 */
        task_t task = pool->queue[pool->head];

        /* head 向后移一位，越界时绕回 0（环形队列） */
        pool->head = (pool->head + 1) % TASK_QUEUE_SIZE;
        pool->count--;   /* 任务被取走，计数减 1 */

        pthread_mutex_unlock(&pool->lock);  /* 离开临界区 */

        /* ----------------- 执行任务 ----------------- */
        /* 调用用户传入的任务函数 func(arg)。
         * 这段代码在锁外面执行，不会阻塞其他线程。 */
        task.func(task.arg);
    }

    return NULL;  /* 线程正常退出 */
}

/* ================================================================
 * threadpool_create — 创建线程池
 *
 * 分配并初始化线程池结构体：
 *   mutex、cond、线程数组、任务队列。
 * 启动 N 个 worker 线程，立即开始等待任务。
 *
 * @param thread_num  工作线程数量
 * @return            线程池指针，失败返回 NULL
 * ================================================================ */
threadpool_t *threadpool_create(int thread_num)
{
    int i = 0;

    /* 分配线程池结构体（一个 pool 管理所有线程） */
    threadpool_t *pool = (threadpool_t *)malloc(sizeof(threadpool_t));
    if (pool == NULL) {
        return NULL;   /* 内存不足 */
    }

    /* 初始化互斥锁
     * NULL 表示默认属性：非递归锁，进程退出自动释放。
     * 互斥锁用于保护：head、tail、count、shutdown 等共享状态。 */
    if (pthread_mutex_init(&pool->lock, NULL) != 0) {
        free(pool);
        return NULL;
    }

    /* 初始化条件变量
     * cond 用于：消费者（无任务时）阻塞等待，生产者（有任务时）唤醒消费者。 */
    if (pthread_cond_init(&pool->cond, NULL) != 0) {
        pthread_mutex_destroy(&pool->lock);
        free(pool);
        return NULL;
    }

    /* 分配工作线程数组
     * 每个 pthread_t 代表一个线程 ID（类似句柄）。 */
    pool->threads = (pthread_t *)malloc(sizeof(pthread_t) * thread_num);
    if (pool->threads == NULL) {
        pthread_cond_destroy(&pool->cond);
        pthread_mutex_destroy(&pool->lock);
        free(pool);
        return NULL;
    }

    /* 启动 N 个工作线程
     *
     * pthread_create 参数说明：
     *   &pool->threads[i]  ：输出参数，线程 ID 写到这里
     *   NULL               ：线程属性（默认属性：可joinable、非分离）
     *   worker_loop        ：线程入口函数
     *   (void *)pool       ：传给 worker_loop 的参数（线程需要知道 pool 指针）
     *
     * 线程创建可能失败（如系统线程数超限），此时需要回滚：销毁已创建的线程。 */
    for (i = 0; i < thread_num; i++) {
        if (pthread_create(&pool->threads[i], NULL, worker_loop, (void *)pool) != 0) {
            /* 创建第 i 个线程失败，回滚已创建的 i 个线程 */
            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);  /* 等待线程结束 */
            }
            pthread_cond_destroy(&pool->cond);
            pthread_mutex_destroy(&pool->lock);
            free(pool->threads);
            free(pool);
            return NULL;
        }
    }

    /* 初始化队列状态（此时队列为空） */
    pool->thread_count = thread_num;
    pool->head = 0;
    pool->tail = 0;
    pool->count = 0;
    pool->shutdown = 0;   /* 尚未关闭 */

    return pool;
}

/* ================================================================
 * threadpool_destroy — 销毁线程池
 *
 * 优雅关闭策略：
 *   1. 设置 shutdown 标志
 *   2. 广播唤醒所有阻塞在 cond 上的 worker（让它们看到 shutdown = 1 并退出）
 *   3. 逐个 pthread_join 等待线程结束
 *   4. 释放所有资源
 *
 * 注意：调用此函数时，队列中可能还有未执行完的任务。
 *       worker 会继续执行完当前任务，然后看到 shutdown = 1 并退出。
 *
 * @param pool  线程池指针
 * ================================================================ */
void threadpool_destroy(threadpool_t *pool)
{
    int i = 0;

    if (pool == NULL) {
        return;
    }

    /* 第 1 步：设置 shutdown 标志
     *
     * 在锁内设置，这样 worker 线程从 cond_wait 返回时，
     * while 条件（pool->shutdown == 1）成立，从而正确退出。 */
    pthread_mutex_lock(&pool->lock);
    pool->shutdown = 1;
    pthread_mutex_unlock(&pool->lock);

    /* 第 2 步：广播唤醒
     *
     * pthread_cond_signal 只会唤醒一个等待者（通常按 FIFO 顺序）。
     * 但如果有多个 worker 在等待，全部需要被唤醒才能退出。
     * pthread_cond_broadcast 向所有等待者发信号。 */
    pthread_cond_broadcast(&pool->cond);

    /* 第 3 步：等待所有工作线程结束
     *
     * pthread_join 阻塞，直到对应线程从 worker_loop 返回。
     * 线程退出顺序取决于任务执行速度，但最终所有线程都会退出。 */
    for (i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    /* 第 4 步：释放资源（按依赖关系逆序） */
    free(pool->threads);                 /* 先释放线程数组 */
    pthread_mutex_destroy(&pool->lock);  /* 销毁互斥锁 */
    pthread_cond_destroy(&pool->cond);   /* 销毁条件变量 */
    free(pool);                          /* 最后释放 pool 结构体本身 */
}

/* ================================================================
 * threadpool_add_task — 往线程池里添加一个任务
 *
 * 生产者调用：将任务 push 到队列，唤醒一个空闲的 worker 来处理。
 *
 * @param pool  线程池指针
 * @param func  任务函数指针，签名必须是 void (*)(void*)
 * @param arg   传给任务函数的参数（可以是任意指针）
 * @return      0 成功，-1 失败（pool 或 func 为 NULL，或队列满）
 * ================================================================ */
int threadpool_add_task(threadpool_t *pool, task_func_t func, void *arg)
{
    if (pool == NULL || func == NULL) {
        return -1;
    }

    /* 进入临界区：操作共享队列需要加锁 */
    pthread_mutex_lock(&pool->lock);

    /* 检查队列状态：
     *   shutdown == 1    → 线程池正在关闭，不接受新任务
     *   count >= QUEUE_SIZE → 队列满了 */
    if (pool->shutdown || pool->count >= TASK_QUEUE_SIZE) {
        pthread_mutex_unlock(&pool->lock);
        return -1;
    }

    /* 将任务放入队列尾部 */
    pool->queue[pool->tail].func = func;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % TASK_QUEUE_SIZE;  /* 环形移动 */
    pool->count++;   /* 任务计数加 1 */

    /* 唤醒一个正在 cond 上等待的 worker 线程。
     *
     * 为什么用 signal 而非 broadcast？
     *   signal 只唤醒一个 worker。由于队列刚加入了任务，
     *   只需要一个 worker 来处理即可。broadcast 会唤醒全部，
     *   但唤醒的 worker 们发现队列可能只有 1 个任务时，
     *   其他的会重新进入 wait，效率略低。
     *
     * 这里用 signal 是标准优化。 */
    pthread_cond_signal(&pool->cond);

    pthread_mutex_unlock(&pool->lock);
    return 0;
}
