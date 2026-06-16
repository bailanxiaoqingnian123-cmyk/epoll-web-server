/*
 * log.c — 日志模块
 *
 * 功能：
 *   1. log_init  ：以追加模式（"a"）打开 log/server.log
 *   2. log_write ：线程安全的日志写入，支持 4 个级别
 *   3. log_close ：关闭日志文件，释放资源
 *
 * 线程安全性：
 *   - 所有写操作用 pthread_mutex_t 保护，保证多线程并发安全。
 *   - fflush(g_log_fp) 每次写完立即刷盘，崩溃时日志不丢失。
 *
 * 日志格式：
 *   [2026-06-15 19:30:00] [INFO ] some message here
 *   [时间戳           ] [级别 ] [用户消息          ]
 */

#include "log.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

/* ------------------------------------------------------------
 * 全局变量（static，仅本编译单元可见）
 * ------------------------------------------------------------ */

/** 日志文件指针，NULL 表示未打开或已关闭 */
static FILE *g_log_fp = NULL;

/**
 * 保护日志文件操作的互斥锁。
 * PTHREAD_MUTEX_INITIALIZER 是静态初始化宏，等价于：
 *   pthread_mutex_t g_log_lock;
 *   pthread_mutex_init(&g_log_lock, NULL);
 * 好处是不需要判断返回值，在任何代码位置都可以使用。 */
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

/** 日志级别过滤：只记录 >= g_min_level 的日志，默认为 LOG_INFO */
static log_level_t g_min_level = LOG_INFO;

/* ------------------------------------------------------------
 * level_str — 将日志级别枚举转为字符串（4 字符固定宽度）
 * ------------------------------------------------------------ */
static const char *level_str(log_level_t level)
{
    switch (level) {
        case LOG_DEBUG: return "DEBUG";  /* 调试信息，开发时使用 */
        case LOG_INFO:  return "INFO ";  /* 一般信息，正常运行时的有意义事件 */
        case LOG_WARN:  return "WARN ";  /* 警告，可能有问题但不影响运行 */
        case LOG_ERROR: return "ERROR";  /* 错误，功能受损 */
        default:        return "?????";
    }
}

/* ================================================================
 * log_init — 初始化日志模块
 *
 * 以追加模式（"a"）打开 log/server.log：
 *   - 文件不存在时自动创建
 *   - 文件存在时从末尾追加，不覆盖旧内容
 *
 * 如果打开失败（如目录不存在），打印到 stderr 作为 fallback，
 * 保证程序不会因为日志打开失败而崩溃。
 * ================================================================ */
void log_init(void)
{
    /* "a" 表示 append 模式：写入总是追加到文件末尾 */
    g_log_fp = fopen("log/server.log", "a");
    if (!g_log_fp) {
        /* fopen 失败打印到 stderr 作为 fallback */
        fprintf(stderr, "log_init: cannot open log/server.log\n");
    }
}

/* ================================================================
 * log_write — 写一条日志
 *
 * 线程安全实现步骤：
 *   1. 过滤：检查日志级别，低于 g_min_level 直接返回
 *   2. 拼时间戳：调用 localtime_r 线程安全地获取本地时间
 *   3. 拼消息：用 va_list 处理可变参数，vsnprintf 防止缓冲区溢出
 *   4. 拿锁：pthread_mutex_lock
 *   5. 写文件：有文件写文件，无文件写 stderr
 *   6. 刷盘：fflush 立即落盘，保证崩溃时数据不丢
 *   7. 放锁：pthread_mutex_unlock
 *
 * @param level  日志级别（LOG_DEBUG / LOG_INFO / LOG_WARN / LOG_ERROR）
 * @param fmt    printf 风格的格式字符串
 * @param ...    可变参数列表
 * ================================================================ */
void log_write(log_level_t level, const char *fmt, ...)
{
    /* 第 1 步：级别过滤
     * 日志级别数值越小越重要（如 LOG_DEBUG = 0 最低，LOG_ERROR = 3 最高）。
     * 传入 level < g_min_level 时跳过。 */
    if (level < g_min_level)
        return;

    /* 第 2 步：获取当前时间
     *
     * time(NULL) 返回自 1970-01-01 00:00:00 UTC 起的秒数（time_t）。
     * localtime_r 是线程安全版本（无锁），返回本地时间的分解结构体。
     *
     * 为什么不直接用 localtime()？
     *   localtime() 使用静态共享 buffer，非线程安全。
     *   localtime_r() 每个调用者有独立的 tm_buf，线程安全。 */
    time_t now = time(NULL);
    struct tm tm_buf;
    localtime_r(&now, &tm_buf);
    char timebuf[32];
    /* %Y-%m-%d %H:%M:%S 格式化为 "2026-06-15 19:30:00" */
    strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm_buf);

    /* 第 3 步：格式化用户消息
     *
     * va_list / va_start / vsnprintf / va_end 是处理可变参数的 标准 C 宏。
     * vsnprintf 是 snprintf 的安全版本，第三个参数是缓冲区大小。
     * 这样用户可以传任意长度的格式字符串，而不会越界。 */
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);         /* 开始遍历，fmt 之后第一个参数 */
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);                /* 结束遍历 */

    /* 第 4 步：拿锁，原子地写入日志 */
    pthread_mutex_lock(&g_log_lock);

    /* 第 5 步：写日志
     *
     * 有两种输出目标：
     *   - 有文件：写入 log/server.log + fflush 立即落盘
     *   - 无文件：写入 stderr（fallback 路径）
     *
     * fflush 在每次写完后调用，可以确保即使程序 crash，
     * 操作系统 kernel buffer 的数据也能在关闭时正确写入磁盘。
     * 代价是 IO 次数增多影响性能，生产环境可考虑用 setvbuf 改为行缓冲。 */
    if (g_log_fp) {
        fprintf(g_log_fp, "[%s] [%s] %s\n", timebuf, level_str(level), msg);
        fflush(g_log_fp);   /* 立即落盘，崩溃也能看到 */
    } else {
        /* 初始化失败时的 fallback：直接写到标准错误 */
        fprintf(stderr, "[%s] [%s] %s\n", timebuf, level_str(level), msg);
    }

    pthread_mutex_unlock(&g_log_lock);
}

/* ================================================================
 * log_close — 关闭日志文件
 *
 * 关闭前拿锁，确保没有其他线程正在写日志。
 * 关闭后将 g_log_fp 置 NULL，防止关闭后误写。
 * ================================================================ */
void log_close(void)
{
    pthread_mutex_lock(&g_log_lock);
    if (g_log_fp) {
        fclose(g_log_fp);   /* 关闭文件，kernel buffer 自动 flush */
        g_log_fp = NULL;     /* 置 NULL，log_write 会走 stderr fallback */
    }
    pthread_mutex_unlock(&g_log_lock);
}
