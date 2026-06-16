#include "log.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

static FILE           *g_log_fp   = NULL;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
static log_level_t     g_min_level = LOG_INFO;

static const char *level_str(log_level_t level) {
    switch (level) {
        case LOG_DEBUG: return "DEBUG";
        case LOG_INFO:  return "INFO ";
        case LOG_WARN:  return "WARN ";
        case LOG_ERROR: return "ERROR";
        default:        return "?????";
    }
}

void log_init(void) {
    g_log_fp = fopen("log/server.log", "a");
    if (!g_log_fp) {
        fprintf(stderr, "log_init: cannot open log/server.log\n");
    }
}

void log_write(log_level_t level, const char *fmt, ...) {
    if (level < g_min_level) return;

    /* 拼时间戳：2026-06-15 19:30:00 */
    time_t     now = time(NULL);
    struct tm  tm_buf;
    localtime_r(&now, &tm_buf);
    char timebuf[32];
    strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm_buf);

    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_log_lock);
    if (g_log_fp) {
        fprintf(g_log_fp, "[%s] [%s] %s\n", timebuf, level_str(level), msg);
        fflush(g_log_fp);   /* 立即落盘，崩溃也能看到 */
    } else {
        fprintf(stderr, "[%s] [%s] %s\n", timebuf, level_str(level), msg);
    }
    pthread_mutex_unlock(&g_log_lock);
}

void log_close(void) {
    pthread_mutex_lock(&g_log_lock);
    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    pthread_mutex_unlock(&g_log_lock);
}
