#include "epoll_server.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

static volatile int g_running = 1;

static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
}

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options]\n"
            "Options:\n"
            "  -p <port>       Port to listen on (default: 8080)\n"
            "  -w <www_root>   Web root directory (default: ./www)\n"
            "  -t <threads>    Number of threads (default: 4)\n"
            "  -h              Show this help\n",
            prog);
}

int main(int argc, char *argv[]) {
    int port = PORT;
    char www_root[256] = "www";
    int thread_num = THREAD_NUM;

    int opt;
    while ((opt = getopt(argc, argv, "p:w:t:h")) != -1) {
        switch (opt) {
            case 'p':
                port = atoi(optarg);
                break;
            case 'w':
                strncpy(www_root, optarg, sizeof(www_root) - 1);
                break;
            case 't':
                thread_num = atoi(optarg);
                break;
            case 'h':
                print_usage(argv[0]);
                return 0;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    signal(SIGINT,  signal_handler);
    signal(SIGTERM, signal_handler);

    server_ctx_t ctx;
    if (epoll_init(&ctx, port, www_root, thread_num) < 0) {
        LOGE("Server init failed");
        return 1;
    }

    epoll_run(&ctx);
    epoll_shutdown(&ctx);
    return 0;
}
