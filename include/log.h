#ifndef LOG_H
#define LOG_H

typedef enum {
    LOG_DEBUG = 0,
    LOG_INFO  = 1,
    LOG_WARN  = 2,
    LOG_ERROR = 3
} log_level_t;

/* 初始化日志（打开 log/server.log） */
void log_init(void);

/* 写一条日志 */
void log_write(log_level_t level, const char *fmt, ...);

/* 关闭日志文件 */
void log_close(void);

#endif
