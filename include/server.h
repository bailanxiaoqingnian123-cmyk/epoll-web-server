#ifndef __SERVER_H__
#define __SERVER_H__

/* 初始化服务器：创建 socket、bind、listen、创建 epoll、创建线程池
 * 成功返回 0，失败返回 -1
 */
 int server_init(int port, const char *www_root, int thread_num);

 /* 启动事件循环（阻塞直到 g_running = 0） */
 void server_run(void);

 /* 关闭服务器、释放资源 */
 void server_shutdown(void);

#endif

