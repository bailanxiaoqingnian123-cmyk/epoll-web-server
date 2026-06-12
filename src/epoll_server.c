#include "epoll_server.h"
#include "http_parser.h"
#include "threadpool.h"
#include "log.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <dirent.h>

static threadpool_t *g_pool = NULL;
static char g_www_root[256] = {0};
//static char g_buf[BUF_SIZE];
static volatile int g_running = 1;

static void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int create_listen_socket(int port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        LOGE("socket() failed: %s", strerror(errno));
        return -1;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons((uint16_t)port);

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        LOGE("bind() failed: %s", strerror(errno));
        close(sock);
        return -1;
    }

    if (listen(sock, 128) < 0) {
        LOGE("listen() failed: %s", strerror(errno));
        close(sock);
        return -1;
    }

    LOGI("Listening on port %d", port);
    return sock;
}

static void send_static_file(int client_fd, const char *uri, http_response_t *resp) {
    char filepath[768];
    char decoded_uri[512];

    if (strcmp(uri, "/") == 0 || uri[0] == '\0') {
        snprintf(decoded_uri, sizeof(decoded_uri), "/index.html");
    } else {
        urldecode(uri, decoded_uri, sizeof(decoded_uri));
    }

    snprintf(filepath, sizeof(filepath), "%s%s", g_www_root, decoded_uri);
    filepath[sizeof(filepath) - 1] = '\0';

    struct stat st;
    if (stat(filepath, &st) < 0 || S_ISDIR(st.st_mode)) {
        if (S_ISDIR(st.st_mode)) {
            size_t fp_len = strlen(filepath);
            if (fp_len < sizeof(filepath) - 11) {
                snprintf(filepath + fp_len, sizeof(filepath) - fp_len, "/index.html");
            }
        }
        if (stat(filepath, &st) < 0) {
            http_response_set_status(resp, HTTP_NOT_FOUND);
            char *body = "404 Not Found";
            http_response_set_body(resp, body, strlen(body), "text/plain");
            LOGW("404: %s", uri);
            return;
        }
    }

    char *file_buf = NULL;
    size_t file_size = 0;
    if (read_file(filepath, &file_buf, &file_size) < 0) {
        http_response_set_status(resp, HTTP_INTERNAL_ERROR);
        char *body = "500 Internal Server Error";
        http_response_set_body(resp, body, strlen(body), "text/plain");
        return;
    }

    char mime_type[64];
    get_mime_type(filepath, mime_type, sizeof(mime_type));
    http_response_set_status(resp, HTTP_OK);
    http_response_set_body(resp, file_buf, file_size, mime_type);
    LOGI("200: %s (%zu bytes)", filepath, file_size);
    free(file_buf);
}

static void handle_api_json(int client_fd, http_request_t *req, http_response_t *resp) {
    char json_response[1024];
    if (strcmp(req->uri, "/api/status") == 0) {
        snprintf(json_response, sizeof(json_response),
            "{\"status\":\"ok\",\"method\":\"%s\",\"uri\":\"%s\"}",
            http_method_str(req->method), req->uri);
        http_response_set_status(resp, HTTP_OK);
        http_response_set_body(resp, json_response, strlen(json_response), "application/json");
    } else if (strcmp(req->uri, "/api/health") == 0) {
        snprintf(json_response, sizeof(json_response),
            "{\"healthy\":true,\"uptime\":\"running\"}");
        http_response_set_status(resp, HTTP_OK);
        http_response_set_body(resp, json_response, strlen(json_response), "application/json");
    } else {
        snprintf(json_response, sizeof(json_response),
            "{\"error\":\"not found\",\"uri\":\"%s\"}", req->uri);
        http_response_set_status(resp, HTTP_NOT_FOUND);
        http_response_set_body(resp, json_response, strlen(json_response), "application/json");
    }
}

static void handle_request(int client_fd) {
    char buf[BUF_SIZE];
    int total = 0;
    int n;

    while ((n = recv(client_fd, buf + total, BUF_SIZE - total - 1, 0)) > 0) {
        total += n;
        buf[total] = '\0';
        if (total >= 4) {
            char *body_start = strstr(buf, "\r\n\r\n");
            if (!body_start) body_start = strstr(buf, "\n\n");
            if (body_start) {
                break;
            }
        }
        if (total >= BUF_SIZE - 1) break;
    }

    if (n <= 0 && total == 0) {
        close(client_fd);
        return;
    }

    http_request_t req;
    if (http_parse_request(buf, (size_t)total, &req) < 0) {
        http_response_t resp;
        http_response_set_status(&resp, HTTP_BAD_REQUEST);
        char *body = "400 Bad Request";
        http_response_set_body(&resp, body, strlen(body), "text/plain");
        char out_buf[256];
        http_build_response(&resp, out_buf, sizeof(out_buf));
        send(client_fd, out_buf, strlen(out_buf), 0);
        close(client_fd);
        return;
    }

    http_response_t resp;
    memset(&resp, 0, sizeof(resp));

    if (starts_with(req.uri, "/api/")) {
        handle_api_json(client_fd, &req, &resp);
    } else if (req.method != HTTP_GET) {
        http_response_set_status(&resp, HTTP_METHOD_NOT_ALLOWED);
        char *body = "405 Method Not Allowed";
        http_response_set_body(&resp, body, strlen(body), "text/plain");
    } else {
        send_static_file(client_fd, req.uri, &resp);
    }

    char out_buf[BUF_SIZE * 4];
    http_build_response(&resp, out_buf, sizeof(out_buf));
    send(client_fd, out_buf, strlen(out_buf), 0);
    close(client_fd);
}

static void *handle_request_wrapper(void *arg) {
    int client_fd = *(int *)arg;
    free(arg);
    handle_request(client_fd);
    return NULL;
}

int epoll_init(server_ctx_t *ctx, int port, const char *www_root, int thread_num) {
    if (!ctx) return -1;
    memset(ctx, 0, sizeof(*ctx));

    log_init("log", "server.log");
    log_set_level(LOG_INFO);

    strncpy(g_www_root, www_root, sizeof(g_www_root) - 1);

    ctx->listen_fd = create_listen_socket(port);
    if (ctx->listen_fd < 0) return -1;

    set_nonblocking(ctx->listen_fd);

    ctx->epoll_fd = epoll_create1(0);
    if (ctx->epoll_fd < 0) {
        LOGE("epoll_create1() failed: %s", strerror(errno));
        close(ctx->listen_fd);
        return -1;
    }

    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET;
    ev.data.fd = ctx->listen_fd;
    if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, ctx->listen_fd, &ev) < 0) {
        LOGE("epoll_ctl() failed: %s", strerror(errno));
        close(ctx->epoll_fd);
        close(ctx->listen_fd);
        return -1;
    }

    ctx->thread_num = thread_num > 0 ? thread_num : THREAD_NUM;
    g_pool = threadpool_create(ctx->thread_num);
    if (!g_pool) {
        LOGE("Failed to create thread pool");
        close(ctx->epoll_fd);
        close(ctx->listen_fd);
        return -1;
    }

    LOGI("Epoll server initialized (epoll ET, %d threads)", ctx->thread_num);
    return 0;
}

int epoll_run(server_ctx_t *ctx) {
    if (!ctx) return -1;

    struct epoll_event events[MAX_EVENTS];

    LOGI("Server is running. Press Ctrl+C to stop.");
    while (g_running) {
        int nfds = epoll_wait(ctx->epoll_fd, events, MAX_EVENTS, -1);
        if (nfds < 0) {
            if (errno == EINTR) continue;
            LOGE("epoll_wait() failed: %s", strerror(errno));
            break;
        }

        for (int i = 0; i < nfds; i++) {
            int fd = events[i].data.fd;

            if (fd == ctx->listen_fd) {
                while (1) {
                    struct sockaddr_in client_addr;
                    socklen_t client_len = sizeof(client_addr);
                    int client_fd = accept(ctx->listen_fd,
                        (struct sockaddr *)&client_addr, &client_len);
                    if (client_fd < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        LOGE("accept() failed: %s", strerror(errno));
                        break;
                    }

                    char client_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
                    LOGI("New connection from %s:%d",
                        client_ip, ntohs(client_addr.sin_port));

                    set_nonblocking(client_fd);

                    struct epoll_event client_ev;
                    client_ev.events  = EPOLLIN | EPOLLET;
                    client_ev.data.fd = client_fd;
                    if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, client_fd, &client_ev) < 0) {
                        LOGE("epoll_ctl(ADD client) failed: %s", strerror(errno));
                        close(client_fd);
                        continue;
                    }
                }
            } else {
                if (events[i].events & (EPOLLERR | EPOLLHUP)) {
                    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                    continue;
                }

                if (events[i].events & EPOLLIN) {
                    int *client_fd = malloc(sizeof(int));
                    if (client_fd) {
                        *client_fd = fd;
                        epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
                        threadpool_add_task(g_pool, handle_request_wrapper, client_fd);
                    } else {
                        close(fd);
                    }
                }
            }
        }
    }

    return 0;
}

void epoll_shutdown(server_ctx_t *ctx) {
    if (!ctx) return;
    if (g_pool) {
        threadpool_destroy(g_pool);
        g_pool = NULL;
    }
    if (ctx->epoll_fd >= 0) close(ctx->epoll_fd);
    if (ctx->listen_fd >= 0) close(ctx->listen_fd);
    log_close();
    LOGI("Server shut down");
}
