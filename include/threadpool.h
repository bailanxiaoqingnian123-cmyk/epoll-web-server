#ifndef __THREADPOOL_H__
#define __THREADPOOL_H__

#define TASK_QUEUE_SIZE 1024

//单个任务
typedef struct {
    void (*func)(void *);
    void *arg;
} task_t;

//线程池结构体
typedef struct threadpool {
    pthread_mutex_t lock;          /* 保护任务队列 */
    pthread_cond_t  cond;          /* 唤醒工作线程 */
    pthread_t      *threads;       /* 工作线程数组 */
    int             thread_count;  /* 线程数量 */
    task_t          queue[TASK_QUEUE_SIZE];  /* 任务队列（数组） */
    int             head;          /* 取任务的索引 */
    int             tail;          /* 放任务的索引 */
    int             count;         /* 当前任务数 */
    int             shutdown;      /* 是否要关闭 */
}threadpool_t;

/* 任务函数类型：接收一个参数，返回 void */
typedef void (*task_func_t)(void *arg);

/* 创建线程池
 * thread_num : 工作线程数量
 * 成功返回线程池指针，失败返回 NULL
 */
threadpool_t *threadpool_create(int thread_num);

/* 销毁线程池（等待所有任务执行完，回收所有线程） */
void threadpool_destroy(threadpool_t *pool);

/* 往线程池里扔一个任务
 * func : 任务函数指针
 * arg  : 传给任务函数的参数
 * 成功返回 0，失败返回 -1
 */
int threadpool_add_task(threadpool_t *pool, task_func_t func, void *arg);

#endif
