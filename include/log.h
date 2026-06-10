#ifndef LOG_H
#define LOG_H

#include <stdio.h>
#include <stdarg.h>

typedef enum {
    LOG_DEBUG = 0,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR
} log_level_t;

#define LOG_MAX_LINE  4096
#define LOG_FILE      "log/server.log"

void log_init(const char *log_dir, const char *filename);
void log_set_level(log_level_t level);
void log_write(log_level_t level, const char *fmt, ...);
void log_close(void);

#define LOGD(fmt, ...) log_write(LOG_DEBUG, "[%s:%d] " fmt, __FILE__, __LINE__, ##__VA_ARGS__)
#define LOGI(fmt, ...) log_write(LOG_INFO,  "[%s:%d] " fmt, __FILE__, __LINE__, ##__VA_ARGS__)
#define LOGW(fmt, ...) log_write(LOG_WARN,  "[%s:%d] " fmt, __FILE__, __LINE__, ##__VA_ARGS__)
#define LOGE(fmt, ...) log_write(LOG_ERROR, "[%s:%d] " fmt, __FILE__, __LINE__, ##__VA_ARGS__)

#endif
