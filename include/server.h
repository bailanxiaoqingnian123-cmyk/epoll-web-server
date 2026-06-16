/*
 * server.h — HTTP 服务器核心模块头文件
 *
 * 对外接口：
 *   server_init    — 初始化（socket + epoll + 线程池）
 *   server_run     — 启动 epoll 事件循环（阻塞）
 *   server_shutdown — 优雅关闭，释放所有资源
 */

#ifndef __SERVER_H__
#define __SERVER_H__

/**
 * server_init — 初始化服务器
 *
 * 在 server_run 之前调用，只调用一次。
 *
 * @param port       监听端口，如 9527
 * @param www_root   www 根目录路径（可以是相对路径或绝对路径）
 * @param thread_num 工作线程数量（建议 4~16）
 * @return 0 成功，-1 失败（打印到 stderr）
 */
int server_init(int port, const char *www_root, int thread_num);

/**
 * server_run — 启动 epoll 主事件循环
 *
 * 内部循环：epoll_wait → accept / 分发任务 → 线程池执行
 * 阻塞当前线程，直到收到 SIGINT/SIGTERM 信号（g_running 置 0）。
 * 函数返回后调用 server_shutdown 完成清理。
 */
void server_run(void);

/**
 * server_shutdown — 关闭服务器，释放资源
 *
 * 调用顺序：
 *   1. 销毁线程池（等待所有任务执行完毕）
 *   2. 关闭 epoll 实例
 *   3. 关闭 listen socket
 *
 * 可多次调用（幂等）。
 */
void server_shutdown(void);

#endif /* __SERVER_H__ */
