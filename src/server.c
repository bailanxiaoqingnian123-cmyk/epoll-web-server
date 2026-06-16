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

static char g_www_root[256];// 全局变量，存 www 根目录
static int g_listen_fd = -1;
static int g_epoll_fd = -1;
static threadpool_t *g_pool = NULL;
static struct epoll_event g_events[TASK_QUEUE_SIZE];

extern volatile int g_running;

/* 初始化服务器：创建 socket、bind、listen、创建 epoll、创建线程池
 * 成功返回 0，失败返回 -1
 */
 int server_init(int port, const char *www_root, int thread_num)
 {
    int socket_fd;
    struct sockaddr_in addr;
    int epoll_fd;
    struct epoll_event ev;
    int on = 1; // SO_REUSEADDR 开关 = 1（开）

    socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd == -1) {
        perror("socket");
        return -1;
    }

    if (setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == -1) {
        perror("setsockopt");
        close(socket_fd);
        return -1;
    }

    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(socket_fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(socket_fd);
        return -1;
    }
    if (listen(socket_fd, 128) == -1) {
        perror("listen");
        close(socket_fd);
        return -1;
    }

    epoll_fd = epoll_create(TASK_QUEUE_SIZE);
    if (epoll_fd == -1) {
        perror("epoll_create");
        close(socket_fd);
        return -1;
    }

    ev.events = EPOLLIN;
    ev.data.fd = socket_fd;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, socket_fd, &ev) == -1) {
        perror("epoll_ctl");
        close(socket_fd);
        close(epoll_fd);
        return -1;
    }

    strncpy(g_www_root, www_root, sizeof(g_www_root) - 1);
    g_www_root[sizeof(g_www_root) - 1] = '\0';

    threadpool_t *threadpool = threadpool_create(thread_num);
    if (threadpool == NULL) {
        fprintf(stderr, "Failed to create threadpool\n");
        close(socket_fd);
        close(epoll_fd);
        return -1;
    }

    g_listen_fd = socket_fd;
    g_epoll_fd = epoll_fd;
    g_pool = threadpool;

    return 0;
 }

static void handle_client(void *arg)
{
    char req_buf[1024];
    int n;
    char file_path[512];
    FILE *fp;
    long file_size;
    char *body;
    const char *ext;
    const char *content_type = "application/octet-stream";
    char resp_buf[65536];
    int resp_len;
    int client_fd = (int)(intptr_t)arg;

    n = read(client_fd, req_buf, sizeof(req_buf));
    if (n <= 0) {
        close(client_fd);
        return ;
    }
    req_buf[n] = '\0';

    http_request_t req;
    if (http_parse_request_line(req_buf, &req) != 0) {
        close(client_fd);
        return;
    }

    snprintf(file_path, sizeof(file_path), "%s%s", g_www_root, req.path);

    fp = fopen(file_path, "rb");
    if (fp == NULL) {
        close(client_fd);
        return;
    }

    fseek(fp, 0, SEEK_END);
    file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    body = malloc(file_size);
    if (body == NULL) {
        fclose(fp);
        close(client_fd);
        return;
    }
    fread(body, 1, file_size, fp);
    fclose(fp);

    ext = strrchr(req.path, '.');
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
            content_type = "application/octet-stream";
    }

    resp_len = http_build_response(resp_buf, sizeof(resp_buf), 200, content_type, body, file_size);

    write(client_fd, resp_buf, resp_len);
    free(body);

    close(client_fd);
}

 /* 启动事件循环（阻塞直到 g_running = 0） */
 void server_run(void)
 {
    int nfds, i;
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    int client_fd;
    struct epoll_event ev;

    while (g_running) {
        nfds = epoll_wait(g_epoll_fd, g_events, TASK_QUEUE_SIZE, 1000);
        if (nfds == -1) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }
        for (i = 0; i < nfds; i++) {
            if (g_events[i].data.fd == g_listen_fd) {
                client_fd = accept(g_listen_fd, (struct sockaddr *)&client_addr, &addr_len);
                if (client_fd == -1) continue;
                ev.events = EPOLLIN;
                ev.data.fd = client_fd;
                if (epoll_ctl(g_epoll_fd, EPOLL_CTL_ADD, client_fd, &ev) == -1) {
                    perror("epoll_ctl");
                    close(client_fd);
                    continue;
                }
            } else {
                epoll_ctl(g_epoll_fd, EPOLL_CTL_DEL, g_events[i].data.fd, NULL);
                threadpool_add_task(g_pool, (task_func_t)handle_client, (void *)(intptr_t)g_events[i].data.fd);
            }
        }
    }

 }

 /* 关闭服务器、释放资源 */
 void server_shutdown(void)
 {
    if (g_pool != NULL) {
        threadpool_destroy(g_pool);
        g_pool = NULL;
    }
    if (g_epoll_fd >= 0) {
        close(g_epoll_fd);
        g_epoll_fd = -1;
    }
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
    }
 }


