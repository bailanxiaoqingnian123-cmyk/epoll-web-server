#ifndef EPOLL_SERVER_H
#define EPOLL_SERVER_H

#include <stdint.h>
#include <sys/epoll.h>

#define MAX_EVENTS  1024
#define BUF_SIZE    8192
#define PORT        8080
#define THREAD_NUM  4

typedef struct {
    int fd;
    char buf[BUF_SIZE];
    int buf_len;
    int pos;
} client_t;

typedef struct {
    int epoll_fd;
    int listen_fd;
    int thread_num;
    char www_root[256];
} server_ctx_t;

int epoll_init(server_ctx_t *ctx, int port, const char *www_root, int thread_num);
int epoll_run(server_ctx_t *ctx);
void epoll_shutdown(server_ctx_t *ctx);

#endif
