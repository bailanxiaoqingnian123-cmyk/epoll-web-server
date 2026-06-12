#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

static FILE *g_log_fp = NULL;
static log_level_t g_log_level = LOG_INFO;
static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;
static char g_log_path[512] = {0};

static const char *level_str[] = {
    [LOG_DEBUG] = "DEBUG",
    [LOG_INFO]  = "INFO ",
    [LOG_WARN]  = "WARN ",
    [LOG_ERROR] = "ERROR"
};

void log_init(const char *log_dir, const char *filename) {
    pthread_mutex_lock(&g_log_mutex);
    snprintf(g_log_path, sizeof(g_log_path), "%s/%s", log_dir, filename);
    g_log_fp = fopen(g_log_path, "a");
    if (!g_log_fp) {
        fprintf(stderr, "Failed to open log file: %s\n", g_log_path);
        g_log_fp = stderr;
    }
    pthread_mutex_unlock(&g_log_mutex);
}

void log_set_level(log_level_t level) {
    g_log_level = level;
}

void log_write(log_level_t level, const char *fmt, ...) {
    if (level < g_log_level) return;

    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", t);

    char line[LOG_MAX_LINE];
    va_list args;
    va_start(args, fmt);
    //int len = vsnprintf(line, sizeof(line), fmt, args);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    pthread_mutex_lock(&g_log_mutex);
    if (g_log_fp) {
        fprintf(g_log_fp, "[%s] [%s] %s\n", timestamp, level_str[level], line);
        fflush(g_log_fp);
    }
    pthread_mutex_unlock(&g_log_mutex);
}

void log_close(void) {
    pthread_mutex_lock(&g_log_mutex);
    if (g_log_fp && g_log_fp != stderr) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    pthread_mutex_unlock(&g_log_mutex);
}
