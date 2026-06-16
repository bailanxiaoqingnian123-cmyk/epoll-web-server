/*
 * server.c — HTTP 服务器核心：epoll 事件循环 + 连接处理
 *
 * 架构概述：
 *
 *   client ──connect──▶ [listen socket] ◀── epoll 监控
 *                                │
 *                         accept() 拿到 client_fd
 *                                │
 *                     epoll_ctl(ADD client_fd)
 *                                │
 *                    epoll_wait 返回可读事件
 *                                │
 *                      交给 threadpool 处理
 *                                │
 *                     worker 线程 ──read──▶ [文件] ──write──▶ client
 *
 * 职责：
 *   - server_init    ：初始化 listen socket + epoll + 线程池
 *   - server_run     ：主循环，epoll_wait 等待事件
 *   - handle_client  ：处理单个 HTTP 请求（读请求、读文件、写响应）
 *   - server_shutdown：释放所有资源
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <errno.h>

#include "server.h"
#include "threadpool.h"
#include "http_parser.h"

/* ------------------------------------------------------------
 * 全局变量
 *   static 限制仅本编译单元可见，防止名字冲突。
 *   g_ 前缀：明确标识全局变量，代码审查时一目了然。
 * ------------------------------------------------------------ */

/** www 根目录绝对路径，如 "/home/user/www" */
static char g_www_root[256];

/** listen socket fd，-1 表示未初始化 */
static int g_listen_fd = -1;

/** epoll 实例 fd，-1 表示未初始化 */
static int g_epoll_fd = -1;

/** 线程池指针，NULL 表示未创建 */
static threadpool_t *g_pool = NULL;

/**
 * epoll_wait 的事件数组，大小与任务队列一致（TASK_QUEUE_SIZE = 1024）。
 * 每次 epoll_wait 返回后，数组中保存已触发的事件。
 */
static struct epoll_event g_events[TASK_QUEUE_SIZE];

/**
 * 声明 main.c 中定义的全局退出标志。
 * main.c:  static volatile int g_running = 1;  （定义）
 * server.c: extern volatile int g_running;     （声明）
 * signal handler 将其置 0，server_run 的主循环检测到后退出。
 */
extern volatile int g_running;

/* ================================================================
 * server_init — 初始化服务器
 *
 * 调用顺序：
 *   1. socket()        创建 TCP socket
 *   2. setsockopt()     打开 SO_REUSEADDR，快速重启服务器
 *   3. bind()           绑定端口
 *   4. listen()        开始监听，backlog = 128
 *   5. epoll_create()  创建 epoll 实例
 *   6. epoll_ctl(ADD)  把 listen socket 加入 epoll 监控
 *   7. threadpool_create() 创建工作线程池
 *
 * @param port       监听端口，如 9527
 * @param www_root   www 根目录绝对路径，如 "www" 或 "/var/www"
 * @param thread_num 工作线程数量
 * @return 0 成功，-1 失败
 * ================================================================ */
int server_init(int port, const char *www_root, int thread_num)
{
    int socket_fd;
    struct sockaddr_in addr;
    int epoll_fd;
    struct epoll_event ev;
    int on = 1; /* SO_REUSEADDR 开关：1 = 打开 */

    /* 第 1 步：创建 TCP socket
     * AF_INET  ：IPv4
     * SOCK_STREAM：面向字节流（TCP）
     * 0         ：由 AF_INET + SOCK_STREAM 自动选择对应协议 */
    socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd == -1) {
        perror("socket");
        return -1;
    }

    /* 第 2 步：打开 SO_REUSEADDR
     *
     * 服务器进程 crash 或 Ctrl+C 退出后，端口通常会处于
     * TIME_WAIT 状态（约 2 分钟），期间无法重新 bind 同端口。
     * 打开 SO_REUSEADDR 后可以立即重新 bind，加快调试循环。
     *
     * 注意：SO_REUSEPORT（Linux 3.9+）可以多进程绑定同端口实现负载均衡，
     *       本项目暂不涉及。 */
    if (setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == -1) {
        perror("setsockopt");
        close(socket_fd);
        return -1;
    }

    /* 第 3 步：填充 sockaddr_in 结构体
     *
     * sin_family    ：地址族，AF_INET 表示 IPv4
     * sin_port      ：端口号，htons() 把主机字节序转网络字节序（大端）
     * sin_addr.s_addr：IP 地址，INADDR_ANY 表示监听所有网卡 */
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;   /* 0.0.0.0，绑定本机所有 IP */

    /* bind 将 socket 与指定地址+端口绑定
     * 绑定失败常见原因：端口被占用、权限不足（非 root 无法绑定 < 1024 端口） */
    if (bind(socket_fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(socket_fd);
        return -1;
    }

    /* 第 4 步：listen 开始监听
     * backlog = 128：已完成三次握手、等待 accept() 的连接队列最大长度。
     * Linux 会将其上限 cap 到 /proc/sys/net/core/somaxconn（通常 4096）。 */
    if (listen(socket_fd, 128) == -1) {
        perror("listen");
        close(socket_fd);
        return -1;
    }

    /* 第 5 步：创建 epoll 实例
     * 参数 size 在 Linux 2.6.8 之后不再代表实际大小（内核会动态扩展），
     * 但必须 > 0，通常设为任务队列大小。 */
    epoll_fd = epoll_create(TASK_QUEUE_SIZE);
    if (epoll_fd == -1) {
        perror("epoll_create");
        close(socket_fd);
        return -1;
    }

    /* 第 6 步：把 listen socket 加入 epoll 监控
     *
     * EPOLLIN：监听"可读"事件——有新连接到达时，listen socket 变为可读。
     * ev.data.fd：事件触发时，epoll_wait 返回的 struct epoll_event 中
     *              可以通过 data.fd 拿到是哪个 fd 触发了事件。
     * EPOLL_CTL_ADD：将 listen socket 添加到 epoll 实例中。 */
    ev.events = EPOLLIN;
    ev.data.fd = socket_fd;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, socket_fd, &ev) == -1) {
        perror("epoll_ctl");
        close(socket_fd);
        close(epoll_fd);
        return -1;
    }

    /* 保存 www 根目录。strncpy 保证最多复制 sizeof-1 字节，最后手动补 '\0'。 */
    strncpy(g_www_root, www_root, sizeof(g_www_root) - 1);
    g_www_root[sizeof(g_www_root) - 1] = '\0';

    /* 第 7 步：创建工作线程池
     *
     * 线程池创建后立即启动 N 个 worker 线程，
     * 这些线程等待任务队列中的任务，处理 HTTP 请求。
     * 这样 accept() 拿到连接后立即交给线程池，主线程不会阻塞在 IO 上。 */
    threadpool_t *threadpool = threadpool_create(thread_num);
    if (threadpool == NULL) {
        fprintf(stderr, "Failed to create threadpool\n");
        close(socket_fd);
        close(epoll_fd);
        return -1;
    }

    /* 保存到全局变量，供 server_run 和 server_shutdown 使用 */
    g_listen_fd = socket_fd;
    g_epoll_fd = epoll_fd;
    g_pool = threadpool;

    return 0;
}

/* ================================================================
 * handle_client — 处理单个 HTTP 请求（在工作线程中执行）
 *
 * 执行流程：
 *   1. read() 读取客户端发来的 HTTP 请求行
 *   2. http_parse_request_line() 解析出 method、path、version
 *   3. 根据 path 拼接文件路径，在 www_root 下找文件
 *   4. fopen() 打开文件，读取全部内容
 *   5. 根据文件扩展名确定 Content-Type
 *   6. http_build_response() 构造 HTTP 响应
 *   7. write() 把响应发回客户端
 *   8. 关闭连接、释放内存
 *
 * @param arg  类型为 void*，实际传的是 int 类型的 client_fd。
 *             线程函数要求 void*，fd 通过 intptr_t 互转来匹配指针宽度。
 * ================================================================ */
static void handle_client(void *arg)
{
    /* 从 void* 中还原 client_fd（fd 是非负 int） */
    int client_fd = (int)(intptr_t)arg;

    char req_buf[1024];     /* HTTP 请求原始文本缓冲区 */
    int n;                  /* read() / write() 的字节数 */
    char file_path[512];    /* 拼接后的文件绝对路径 */
    FILE *fp;               /* 文件指针 */
    long file_size;         /* 文件大小（字节） */
    char *body = NULL;      /* 文件内容（malloc 分配） */
    const char *ext;        /* 文件扩展名指针 */
    const char *content_type = "application/octet-stream"; /* 默认 Content-Type */
    char resp_buf[65536];   /* HTTP 响应缓冲区（头部 + 小文件 body） */
    int resp_len;           /* 实际发送的字节数 */

    /* ------------------------------------------------------------
     * 第 1 步：读取 HTTP 请求
     *
     * read() 从 client socket 读取数据。
     * 返回值：
     *   > 0 ：读到 n 个字节
     *   = 0 ：对端关闭了连接（客户端已断开）
     *   -1 ：出错（可能是被信号打断EINTR，需要重试）
     *
     * 注意：这里只读了第一段数据，未处理粘包/分片场景。
     *       完整实现需要循环 read，直到遇到完整请求行（\r\n）。 */
    n = read(client_fd, req_buf, sizeof(req_buf));
    if (n <= 0) {
        close(client_fd);
        return;
    }
    req_buf[n] = '\0';  /* 末尾加 '\0'，方便字符串函数处理 */

    /* ------------------------------------------------------------
     * 第 2 步：解析 HTTP 请求行
     *
     * HTTP 请求行格式：
     *   GET /index.html HTTP/1.1\r\n
     * 解析后得到 method（GET/POST/HEAD）、path（/index.html）、
     * version（HTTP/1.1）。 */
    http_request_t req;
    if (http_parse_request_line(req_buf, &req) != 0) {
        /* 解析失败（如请求格式不对），直接关闭连接 */
        close(client_fd);
        return;
    }

    /* ------------------------------------------------------------
     * 第 3 步：构造文件路径
     *
     * www_root 末尾不带斜杠（如 "www"），req.path 以斜杠开头（如 "/index.html"），
     * 拼接后得到 "www/index.html"。 */
    snprintf(file_path, sizeof(file_path), "%s%s", g_www_root, req.path);

    /* ------------------------------------------------------------
     * 第 4 步：打开并读取文件
     *
     * "rb"：二进制读取，避免 Windows 下 CRLF 转换问题。
     * 文件不存在、权限不足等都会导致 fopen 返回 NULL。 */
    fp = fopen(file_path, "rb");
    if (fp == NULL) {
        /* 文件不存在或无法读取，静默关闭连接（未返回 404 响应） */
        close(client_fd);
        return;
    }

    /* 获取文件大小：定位到末尾 -> ftell -> 回到开头 */
    fseek(fp, 0, SEEK_END);       /* SEEK_END：从文件末尾计算偏移 */
    file_size = ftell(fp);        /* 返回当前文件指针位置（字节偏移） */
    fseek(fp, 0, SEEK_SET);       /* SEEK_SET：从文件开头定位，偏移 0 */

    /* 分配内存并读取文件内容到内存
     * 注意：file_size 为 0 时 malloc(0) 行为未定义，特殊处理 */
    body = malloc(file_size);
    if (body == NULL) {
        fclose(fp);
        close(client_fd);
        return;
    }
    if (fread(body, 1, file_size, fp) < file_size) {
        /* 读到的字节数少于预期（文件可能在读取过程中被修改或截断），
         * 此时仍按实际读到的长度返回，不算致命错误。 */
    }
    fclose(fp);                    /* 读完了立刻关闭文件描述符 */

    /* ------------------------------------------------------------
     * 第 5 步：根据扩展名确定 Content-Type（MIME 类型）
     *
     * 浏览器根据 Content-Type 决定如何渲染内容（如图片、HTML、PDF）。
     * Content-Type 错误会导致浏览器解析错误。 */
    ext = strrchr(req.path, '.');  /* strrchr 从右向左找 '.'，返回指针 */
    if (ext) {
        if (strcmp(ext, ".html") == 0)
            content_type = "text/html";
        else if (strcmp(ext, ".htm") == 0)
            content_type = "text/html";
        else if (strcmp(ext, ".png") == 0)
            content_type = "image/png";
        else if (strcmp(ext, ".jpg") == 0)
            content_type = "image/jpeg";
        else if (strcmp(ext, ".css") == 0)
            content_type = "text/css";
        else if (strcmp(ext, ".js") == 0)
            content_type = "application/javascript";
        else
            content_type = "application/octet-stream";  /* 未知类型，浏览器下载 */
    }

    /* ------------------------------------------------------------
     * 第 6 步：构造 HTTP 响应
     *
     * HTTP 响应格式：
     *   HTTP/1.1 200 OK\r\n
     *   Content-Type: text/html\r\n
     *   Content-Length: 1234\r\n
     *   \r\n
     *   <body>
     *
     * http_build_response() 将头部和 body 全部序列化到 resp_buf 中。
     * 注意：resp_buf 大小 65536 字节，文件超过 ~64KB 会溢出（见上方说明）。 */
    resp_len = http_build_response(resp_buf, sizeof(resp_buf),
                                   200, content_type, body, file_size);

    /* 第 7 步：发送响应
     * write 可能只发送了部分数据（如网络 buffer 满），这里不严格处理。
     * 关闭连接后 TCP 会重置未发完的数据，对简单静态文件服务器影响不大。 */
    ssize_t sent = write(client_fd, resp_buf, resp_len);
    (void)sent;
    free(body);  /* 释放文件内容的 malloc 内存 */

    /* 第 8 步：关闭客户端连接
     *
     * close(client_fd) 会：
     *   1. 将 client_fd 从 epoll 中移除（主线程已通过 EPOLL_CTL_DEL 处理）
     *   2. 触发 TCP 四次挥手
     *   3. 释放 socket fd
     *
     * 注意：关闭顺序很重要，应先 write() 发完数据，再 close()。
     *       如果先 close()，TCP RST 可能阻止数据被对方接收。 */
    close(client_fd);
}

/* ================================================================
 * server_run — 主事件循环
 *
 * epoll 是 Linux 高性能 IO 多路复用模型，核心思想：
 *   - 一个 epoll 实例同时监控多个 fd 的可读/可写/错误状态
 *   - epoll_wait() 阻塞，直到至少一个 fd 触发关心的事件
 *   - 时间复杂度 O(1)，而不像 select/poll 每次要遍历所有 fd（O(n)）
 *
 * 执行流程：
 *   while (g_running) {
 *       nfds = epoll_wait(...);        // 阻塞等待事件
 *       for (i = 0; i < nfds; i++) {
 *           if (events[i].fd == listen_fd)   // listen socket 可读 → 有新连接
 *               accept() → epoll_ctl(ADD client_fd)
 *           else                                  // client socket 可读 → 有 HTTP 请求
 *               epoll_ctl(DEL client_fd) → threadpool_add_task(handle_client)
 *       }
 *   }
 * ================================================================ */
void server_run(void)
{
    int nfds, i;
    struct sockaddr_in client_addr;   /* 接收客户端地址信息（accept() 填充） */
    socklen_t addr_len = sizeof(client_addr); /* addr 缓冲区大小，accept() 需要 */
    int client_fd;                    /* accept() 返回的客户端 socket fd */
    struct epoll_event ev;            /* epoll_ctl 操作时的事件结构体 */

    /* 反复等待事件，直到收到退出信号 */
    while (g_running) {

        /* epoll_wait 阻塞等待事件
         *
         * 参数说明：
         *   g_epoll_fd       ：epoll 实例
         *   g_events         ：输出数组，存放已触发的事件
         *   TASK_QUEUE_SIZE  ：最多返回这么多事件（防止一次涌入会爆）
         *   1000             ：超时时间（毫秒），1000ms = 1秒
         *
         * 返回值：
         *   > 0 ：有 nfds 个事件触发
         *   = 0 ：超时（没有事件触发）
         *   -1 ：出错，errno == EINTR 表示被信号打断，应重试 */
        nfds = epoll_wait(g_epoll_fd, g_events, TASK_QUEUE_SIZE, 1000);
        if (nfds == -1) {
            if (errno == EINTR)
                continue;   /* 信号打断，不是错误，直接继续 */
            perror("epoll_wait");
            break;          /* 真正出错了，退出循环 */
        }

        /* 遍历所有已触发的事件 */
        for (i = 0; i < nfds; i++) {

            /* 判断是哪种 socket 触发了事件
             *
             * listen socket 触发 EPOLLIN：
             *   → 有新客户端发起 TCP 连接（三次握手已完成）
             *   → accept() 接受连接，得到 client_fd
             *   → 将 client_fd 也加入 epoll 监控（等它发 HTTP 请求）
             *
             * client socket 触发 EPOLLIN：
             *   → 客户端发来了数据（HTTP 请求）
             *   → 将其从 epoll 中移除（防止重复触发）
             *   → 扔进线程池，由 worker 处理具体业务逻辑 */

            if (g_events[i].data.fd == g_listen_fd) {
                /* ------------ 新连接 accept ------------ */
                client_fd = accept(g_listen_fd,
                                   (struct sockaddr *)&client_addr,
                                   &addr_len);
                if (client_fd == -1)
                    continue;  /* accept 失败（如对端已关闭），跳过 */

                /* 将新的 client socket 加入 epoll，监控其可读事件（HTTP 请求到达） */
                ev.events = EPOLLIN;   /* 关心"可读"：数据到达或连接关闭 */
                ev.data.fd = client_fd;
                if (epoll_ctl(g_epoll_fd, EPOLL_CTL_ADD, client_fd, &ev) == -1) {
                    perror("epoll_ctl");
                    close(client_fd); /* 添加失败，关掉 socket */
                    continue;
                }
            } else {
                /* ------------ HTTP 请求处理 ------------ */
                /* 从 epoll 移除，防止事件重复触发
                 * （handle_client 在另一个线程中运行，此时主线程不再监控它） */
                epoll_ctl(g_epoll_fd, EPOLL_CTL_DEL,
                          g_events[i].data.fd, NULL);

                /* 任务函数签名是 void (*)(void*)，所以 fd 要转成 void* 传进去。
                 * intptr_t 是整数到指针的桥梁，保证 32/64 位平台都安全。 */
                threadpool_add_task(g_pool,
                                    (task_func_t)handle_client,
                                    (void *)(intptr_t)g_events[i].data.fd);
            }
        }
    }
}

/* ================================================================
 * server_shutdown — 关闭服务器，释放所有资源
 *
 * 关闭顺序（按依赖关系逆序）：
 *   1. 线程池：停止接收新任务，等待队列中的任务执行完毕，再终止所有线程
 *   2. epoll 实例：关闭 epoll fd，内核释放相关数据结构
 *   3. listen socket：关闭监听 socket，TCP 连接进入关闭流程
 *
 * 设置 fd = -1 是防御性编程：即使 shutdown 被调用多次也不会 double-close。
 * ================================================================ */
void server_shutdown(void)
{
    /* 第 1 步：销毁线程池
     *
     * threadpool_destroy 内部：
     *   1. 设置 pool->shutdown = 1（通知所有 worker 退出）
     *   2. pthread_cond_broadcast() 唤醒所有等待中的 worker
     *   3. pthread_join() 等待每个工作线程结束
     *   4. 释放 mutex、cond、threads 数组、pool 结构体
     *
     * 注意：调用此函数时，可能还有任务在队列中或正在执行。
     *       destroy 会等待所有任务完成（"优雅关闭"），不会强行中断。 */
    if (g_pool != NULL) {
        threadpool_destroy(g_pool);
        g_pool = NULL;
    }

    /* 第 2 步：关闭 epoll 实例
     *
     * epoll_create 创建的内核对象需要在不用时 close() 释放。
     * close() 后该 epoll 实例上的所有 fd 注册自动失效。 */
    if (g_epoll_fd >= 0) {
        close(g_epoll_fd);
        g_epoll_fd = -1;
    }

    /* 第 3 步：关闭 listen socket
     *
     * listen socket 关闭后：
     *   - 不再接收新连接（已在握手中的连接不受影响）
     *   - epoll 自动移除对该 fd 的监控
     *   - 操作系统释放该端口（TIME_WAIT 期间 SO_REUSEADDR 可重用） */
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
    }
}
