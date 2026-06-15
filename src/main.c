#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "server.h"
#include "threadpool.h"
#include "log.h"
#include "http_parser.h"

static volatile int g_running = 1;

static void sig_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

static void print_usage(const char *prog)
{
    fprintf(stderr, "Usage: %s [options]\n"
        "  -p <port>   Port (default: 9527)\n"
        "  -w <dir>    Web root (default: www)\n"
        "  -t <num>    Threads (default: 5)\n"
        "  -h          Help\n",
        prog);
}

int main(int argc, char *argv[])
{
    int port = 9527;
    char www_root[256] = "www";
    int pthread_num = 5;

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
                pthread_num = atoi(optarg);
                break;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    if (server_init(port, www_root, pthread_num) <0) {
        fprintf(stderr, "Server initialization failed\n");
        return 1;
    }

    server_run();

    server_shutdown();

    return 0;
}




















