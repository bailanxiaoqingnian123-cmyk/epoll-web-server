/*
 * log.h — 日志模块头文件
 *
 * 功能：
 *   - 初始化日志文件（log/server.log）
 *   - 按级别写日志（DEBUG / INFO / WARN / ERROR）
 *   - 线程安全的追加写入，崩溃后数据不丢失
 *
 * 使用方法：
 *   log_init();                  // 程序启动时调用一次
 *   log_write(LOG_INFO, "Server started on port %d", port);
 *   log_write(LOG_ERROR, "Connection failed: %s", strerror(errno));
 *   log_close();                 // 程序退出时调用
 *
 * 日志文件示例：
 *   [2026-06-16 15:30:00] [INFO ] Server started on port 9527
 *   [2026-06-16 15:30:01] [DEBUG] New connection from 192.168.1.10
 *   [2026-06-16 15:30:02] [ERROR] File not found: /var/www/missing.png
 */

#ifndef LOG_H
#define LOG_H

/**
 * 日志级别枚举。
 *
 * 数值越小越不重要，数值越大越重要（严重）。
 * g_min_level 默认是 LOG_INFO，意味着 DEBUG 级别的日志不会输出。
 *
 * 生产环境通常设为 LOG_INFO 或 LOG_WARN。
 * 开发调试时可临时设为 LOG_DEBUG。
 */
typedef enum {
    LOG_DEBUG = 0, /**< 调试信息：变量值、函数调用、详细执行路径 */
    LOG_INFO  = 1, /**< 一般信息：服务启动、关闭、连接统计等重要事件 */
    LOG_WARN  = 2, /**< 警告：异常情况但不影响运行，如文件权限问题 */
    LOG_ERROR = 3  /**< 错误：功能受损，需要关注，如连接失败、内存分配失败 */
} log_level_t;

/**
 * log_init — 初始化日志模块
 *
 * 以追加模式（append）打开 log/server.log。
 * 文件不存在时自动创建，目录不存在时打开失败（走 stderr fallback）。
 * 多次调用会重复打开（建议只调用一次）。 */
void log_init(void);

/**
 * log_write — 写一条日志
 *
 * 线程安全，可在任意线程中调用。
 * 写入后立即 fflush 落盘，保证崩溃时日志不丢失。
 *
 * 支持 printf 风格格式化：
 *   log_write(LOG_INFO, "Request from %s:%d", ip, port);
 *   log_write(LOG_ERROR, "malloc failed: %s", strerror(errno));
 *
 * 日志级别过滤由 g_min_level 控制，低于该级别的日志直接丢弃。
 *
 * @param level 日志级别
 * @param fmt   printf 风格格式字符串
 * @param ...   可变参数（与 fmt 中的转换说明符匹配） */
void log_write(log_level_t level, const char *fmt, ...);

/**
 * log_close — 关闭日志文件
 *
 * 线程安全，关闭日志文件并释放相关资源。
 * 关闭后 log_write 会 fallback 到 stderr。
 *
 * 程序退出前应调用，建议放在 main return 之前。
 * 幂等：可多次调用。 */
void log_close(void);

#endif /* LOG_H */
