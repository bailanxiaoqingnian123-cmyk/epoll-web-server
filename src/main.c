/*
 * main.c — HTTP 服务器入口
 *
 * 职责：
 *   1. 解析命令行参数（端口、www 根目录、线程数）
 *   2. 注册 SIGINT/SIGTERM 信号处理器（Ctrl+C / kill 平滑退出）
 *   3. 调用 server_init 完成服务器初始化
 *   4. 调用 server_run 启动主事件循环
 *   5. 调用 server_shutdown 优雅关闭
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "server.h"
#include "threadpool.h"
#include "log.h"
#include "http_parser.h"

/* 运行标志。
 * server.c 中 extern 引用，主事件循环通过此标志感知退出信号。
 * volatile：防止编译器将其优化为寄存器变量，保证信号处理器对其写入在主循环中可见。
 *
 * 注意：不能设为 static —— static 使其仅在 main.c 编译单元内可见，
 *       server.c 的 extern 声明无法链接到它。 */
volatile int g_running = 1;

/* 信号处理器
 *
 * 收到 SIGINT（Ctrl+C）或 SIGTERM（kill）时，
 * 将 g_running 置 0，通知 server_run 的主循环退出。
 *
 * 注意：
 *   - g_running 本身不需要加锁（这里只是单次赋值 int），
 *     编译器在此场景下产生的指令足够安全。
 *   - printf / fprintf 等 IO 函数是信号处理中的不推荐写法，
 *     本函数仅做标志位修改，简单且安全。 */
static void sig_handler(int sig)
{
    (void)sig;  /* 消除"未使用参数"警告，sig 仅用于注册时辨识类型 */
    g_running = 0;
}

/* 打印程序用法说明到 stderr */
static void print_usage(const char *prog)
{
    fprintf(stderr, "Usage: %s [options]\n"
        "  -p <port>   Port (default: 9527)\n"
        "  -w <dir>    Web root (default: www)\n"
        "  -t <num>    Threads (default: 5)\n"
        "  -h          Help\n",
        prog);
}

/* 程序入口 */
int main(int argc, char *argv[])
{
    int port = 9527;          /* 监听端口，默认 9527 */
    char www_root[256] = "www"; /* www 根目录，默认 ./www */
    int pthread_num = 5;       /* 工作线程数，默认 5 */

    /* ------------------------------------------------------------
     * 解析命令行参数
     *
     * getopt() 是 POSIX 标准库函数，逐个解析 argv。
     * 冒号表示该选项需要参数：
     *   -p <port>  带参数
     *   -w <dir>   带参数
     *   -t <num>   带参数
     *   -h         不带参数
     * getopt() 返回匹配到的选项字符，找不到返回 -1。
     * optarg 指向该选项后的实参字符串。 */
    int opt;
    while ((opt = getopt(argc, argv, "p:w:t:h")) != -1) {
        switch (opt) {
            case 'p':
                port = atoi(optarg);       /* 字符串转 int，atoi 不做错误检查 */
                break;
            case 'w':
                strncpy(www_root, optarg, sizeof(www_root) - 1);
                www_root[sizeof(www_root) - 1] = '\0';
                break;
            case 't':
                pthread_num = atoi(optarg);
                break;
            default:                        /* 未知选项或 -h */
                print_usage(argv[0]);
                return 1;
        }
    }

    /* ------------------------------------------------------------
     * 注册信号处理器
     *
     * SIGINT  — 用户在终端按 Ctrl+C，发送此信号
     * SIGTERM — kill 命令默认发送的信号（可以被捕获）
     *
     * signal() 将 sig_handler 与这两个信号关联，
     * 信号到达时自动调用 sig_handler，将 g_running 置 0，
     * 从而让 server_run 的 while(g_running) 循环自然退出。 */
    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    /* ------------------------------------------------------------
     * 初始化服务器
     *
     * server_init 内部完成：
     *   socket() -> setsockopt() -> bind() -> listen()
     *   epoll_create() + epoll_ctl(ADD listen_fd)
     *   threadpool_create()
     * 任何一步失败返回 -1，main 打印错误并退出。 */
    if (server_init(port, www_root, pthread_num) < 0) {
        fprintf(stderr, "Server initialization failed\n");
        return 1;
    }

    printf("[server] listening on 0.0.0.0:%d  www_root=%s  threads=%d\n",
           port, www_root, pthread_num);
    fflush(stdout);

    /* 主循环：server_run 会阻塞，直到 g_running 被信号处理器置 0 */
    server_run();

    /* 优雅关闭：回收线程池、关闭 epoll fd、关闭 listen fd */
    server_shutdown();

    return 0;
}
