/*
 * threadpool.h — 线程池模块头文件
 *
 * 线程池核心概念：
 *   - 预先创建 N 个工作线程（worker）
 *   - 线程从共享任务队列中取任务执行
 *   - 无任务时线程阻塞，不消耗 CPU
 *
 * 队列策略：环形队列（FIFO）
 *   head：取任务的位置（消费者指针）
 *   tail：放任务的位置（生产者指针）
 *   count：当前队列中的任务数量
 *
 * 同步原语：
 *   pthread_mutex_t — 保护队列的并发访问
 *   pthread_cond_t  — 队列空时 worker 阻塞等任务
 */

#ifndef __THREADPOOL_H__
#define __THREADPOOL_H__

/**
 * 任务队列容量上限。
 *
 * 设计考量：
 *   - 不能太大：浪费内存；不能太小：请求高峰时队列满导致丢任务
 *   - 1024 对于中小型服务器足够（每任务约几十字节，内存 < 1MB）
 *   - 实际超过此限制时 threadpool_add_task 返回 -1，调用方需自行处理
 */
#define TASK_QUEUE_SIZE 1024

/**
 * 单个任务结构体。
 *
 * func：指向任务处理函数的指针，签名必须是 void (*)(void*)
 * arg ：传给任务函数的参数（由调用方负责生命周期）
 *
 * 注意：func 和 arg 都是裸指针，线程池不管理它们的生命周期。
 *       调用 threadpool_add_task 前确保参数有效，任务完成后自行释放。
 */
typedef struct {
    void (*func)(void *);  /**< 任务处理函数指针 */
    void *arg;             /**< 传给 func 的参数 */
} task_t;

/**
 * 线程池结构体。
 *
 * 所有字段均为内部实现细节，外部代码不应直接访问。
 * 对外只通过 threadpool_create / threadpool_add_task / threadpool_destroy 操作。
 */
typedef struct threadpool {
    /** 互斥锁，保护 head / tail / count / shutdown 等共享状态 */
    pthread_mutex_t lock;

    /** 条件变量，队列空时 worker 在此等待 */
    pthread_cond_t  cond;

    /** 工作线程数组，大小为 thread_count */
    pthread_t      *threads;

    /** 工作线程数量（threadpool_create 传入的值） */
    int             thread_count;

    /** 任务队列（环形数组，大小固定 TASK_QUEUE_SIZE） */
    task_t          queue[TASK_QUEUE_SIZE];

    /** head：下一个待取任务的位置（消费者索引） */
    int             head;

    /** tail：下一个待放任务的位置（生产者索引） */
    int             tail;

    /** 当前队列中的任务数量（用于判断队列空/满） */
    int             count;

    /** shutdown 标志：1 = 线程池正在关闭，不再接受新任务 */
    int             shutdown;
} threadpool_t;

/**
 * 任务函数类型别名。
 *
 * 所有传给 threadpool_add_task 的函数必须符合此签名。
 * 示例：
 *   void my_task(void *arg) { int fd = *(int*)arg; ... }
 *   threadpool_add_task(pool, (task_func_t)my_task, &my_fd);
 */
typedef void (*task_func_t)(void *arg);

/**
 * threadpool_create — 创建并初始化线程池
 *
 * 创建 N 个工作线程，立即启动并进入等待任务状态。
 *
 * @param thread_num 工作线程数量（建议 4~16，太多了线程切换开销大）
 * @return 线程池指针（后续传给 add_task / destroy），失败返回 NULL
 */
threadpool_t *threadpool_create(int thread_num);

/**
 * threadpool_destroy — 销毁线程池
 *
 * 优雅关闭流程：
 *   1. 设置 shutdown = 1
 *   2. 唤醒所有等待中的 worker
 *   3. 等待所有 worker 线程退出（pthread_join）
 *   4. 释放 mutex / cond / threads / pool
 *
 * 注意：调用时队列中未执行的任务会继续执行完毕，不会被丢弃。
 *       关闭完成后不能再 add_task。
 *
 * @param pool 线程池指针，NULL 时直接返回
 */
void threadpool_destroy(threadpool_t *pool);

/**
 * threadpool_add_task — 往线程池中添加一个任务
 *
 * 线程安全，可从任意线程调用（包括主线程和信号处理函数，但要谨慎）。
 *
 * @param pool  线程池指针，不能为 NULL
 * @param func  任务处理函数，不能为 NULL
 * @param arg   传给 func 的参数（可以是任意指针）
 * @return 0 成功，-1 失败（pool/func 为 NULL，或队列满，或线程池已关闭）
 */
int threadpool_add_task(threadpool_t *pool, task_func_t func, void *arg);

#endif /* __THREADPOOL_H__ */
