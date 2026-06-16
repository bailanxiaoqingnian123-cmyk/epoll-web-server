/*
 * http_parser.c — HTTP 协议解析与响应构建
 *
 * HTTP 请求行格式（RFC 7230）：
 *   <method> <request-target> <HTTP-version>\r\n
 *   例如：GET /index.html HTTP/1.1\r\n
 *
 * HTTP 响应格式（RFC 7230）：
 *   <HTTP-version> <status-code> <reason-phrase>\r\n
 *   <header-field>\r\n
 *   ...
 *   \r\n
 *   <message-body>
 *
 * 本模块仅实现最基础的请求行解析和固定格式响应构建，
 * 不支持：请求头解析、Keep-Alive、chunked 编码、HTTPS 等。
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "http_parser.h"

/* ================================================================
 * http_parse_request_line — 解析 HTTP 请求行
 *
 * 输入示例：
 *   "GET /index.html HTTP/1.1\r\nHost: localhost\r\n..."
 *
 * 解析结果填充到 req 结构体：
 *   req.method  = HTTP_METHOD_GET
 *   req.path    = "/index.html"
 *   req.version = "HTTP/1.1"
 *
 * 实现思路：逐段扫描字符串，遇到空格分隔符就截断。
 *
 * 为什么不直接用 sscanf？
 *   sscanf 处理不完整数据时可能读到缓冲区之外，
 *   手动扫描可以精确控制边界，更安全。
 *
 * @param raw  HTTP 请求原始文本（以 '\0' 结尾）
 * @param req  解析结果输出结构体指针
 * @return     0 成功，-1 失败（格式不对）
 * ================================================================ */
int http_parse_request_line(const char *raw, http_request_t *req)
{
    int i = 0, j = 0;
    const char *p = raw;

    /* 参数校验 */
    if (raw == NULL || req == NULL) {
        return -1;
    }

    /* 清零 req 结构体，防止残留旧数据 */
    memset(req, 0, sizeof(*req));

    /* ---------- 解析第一段：method ----------
     *
     * 扫描到空格或 '\0' 为止，i 最终指向空格位置。
     * 示例："GET /index.html HTTP/1.1"
     *   p[0..2] = "GET", p[3] = ' '
     *
     * 注意：method 解析放在最后才识别，是因为前面没有留出存储空间，
     *       实际应先解析 method，再解析 path 和 version。
     *       这里把识别逻辑放在末尾是代码顺序问题，不影响功能。 */
    while (p[i] != ' ' && p[i] != '\0') {
        i++;
    }
    if (p[i] == '\0')
        return -1;  /* 请求行格式不对，找不到空格分隔符 */
    i++;  /* 跳过空格，指向 path 起始位置 */

    /* ---------- 解析第二段：request-target（path） ----------
     *
     * 从空格后开始，扫描到下一个空格为止。
     * j 是 path 缓冲区的写入索引，限制最多 sizeof(req->path)-1 字符。 */
    j = 0;
    while (p[i] != ' ' && p[i] != '\0' && j < (int)sizeof(req->path) - 1) {
        req->path[j++] = p[i++];
    }
    req->path[j] = '\0';  /* 手动补字符串结束符 */
    if (p[i] == '\0')
        return -1;  /* 格式不对，path 后没有 HTTP 版本 */
    i++;  /* 跳过空格，指向 version 起始位置 */

    /* ---------- 解析第三段：HTTP-version ----------
     *
     * HTTP/1.1 以 '\r'（RFC 规定）结尾，所以遇到 '\r' 也停止扫描。
     * 版本号通常不超过 16 字节（留有余量）。 */
    j = 0;
    while (p[i] != '\r' && p[i] != '\0' && j < (int)sizeof(req->version) - 1) {
        req->version[j++] = p[i++];
    }
    req->version[j] = '\0';

    /* ---------- 识别 HTTP 方法 ----------
     *
     * strncmp 比较前 N 个字符，相同返回 0。
     * method 是请求行第一段，这里直接用 p（原始指针）比较。 */
    if (strncmp(p, "GET", 3) == 0)
        req->method = HTTP_METHOD_GET;
    else if (strncmp(p, "POST", 4) == 0)
        req->method = HTTP_METHOD_POST;
    else if (strncmp(p, "HEAD", 4) == 0)
        req->method = HTTP_METHOD_HEAD;
    else
        req->method = HTTP_METHOD_UNKNOWN;

    return 0;
}

/* ================================================================
 * get_status_string — 根据 HTTP 状态码返回对应的原因短语
 *
 * RFC 7231 定义的标准原因短语：
 *   200 OK                      — 请求成功
 *   404 Not Found               — 资源不存在
 *   500 Internal Server Error   — 服务器内部错误
 * ================================================================ */
static const char *get_status_string(int status)
{
    switch (status) {
        case 200: return "OK";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default:  return "Unknown";
    }
}

/* ================================================================
 * http_build_response — 构造完整的 HTTP 响应
 *
 * HTTP 响应各部分之间用 \r\n（CRLF）分隔，这是 HTTP 协议的规定。
 *
 * 响应格式：
 *   HTTP/1.1 200 OK\r\n
 *   Content-Type: text/html\r\n
 *   Content-Length: 1234\r\n
 *   \r\n
 *   <body>
 *
 * 注意：本函数将头部和 body 一次性序列化到 buf 中。
 *       buf 必须足够大（头部约 200 字节 + body）。
 *       如果 body > 64KB，resp_buf[65536] 会溢出。
 *
 * @param buf         输出缓冲区
 * @param buf_size    缓冲区大小
 * @param status      HTTP 状态码（200、404、500）
 * @param content_type Content-Type 字段，如 "text/html"
 * @param body        响应体数据（文件内容）
 * @param body_len    响应体长度（字节）
 * @return            写入缓冲区的总字节数，失败返回 -1
 * ================================================================ */
int http_build_response(char *buf, int buf_size, int status,
                        const char *content_type,
                        const void *body, int body_len)
{
    int offset = 0;   /* 累计已写入的字节数 */
    int n = 0;       /* 本次 snprintf 写入的字节数（不含 '\0'） */

    /* 第 1 行：状态行
     * 格式：HTTP/1.1 <status-code> <reason-phrase>\r\n
     * snprintf 返回"本应写入的字符数"（不计 '\0'），超过 buf_size 时返回负数或截断。 */
    n = snprintf(buf + offset, buf_size - offset,
                 "HTTP/1.1 %d %s\r\n", status, get_status_string(status));
    if (n < 0 || n >= buf_size - offset)
        return -1;  /* 缓冲区太小或格式化失败 */
    offset += n;

    /* 第 2 行：Content-Type，告诉浏览器数据类型 */
    n = snprintf(buf + offset, buf_size - offset,
                 "Content-Type: %s\r\n", content_type);
    if (n < 0 || n >= buf_size - offset)
        return -1;
    offset += n;

    /* 第 3 行：Content-Length，告诉浏览器 body 的字节数
     * 浏览器据此判断响应是否完整。 */
    n = snprintf(buf + offset, buf_size - offset,
                 "Content-Length: %d\r\n", body_len);
    if (n < 0 || n >= buf_size - offset)
        return -1;
    offset += n;

    /* 第 4 行：空行，标志头部结束、body 开始
     * \r\n\r\n 即两个 CRLF，是头部结束的法定分隔符。 */
    n = snprintf(buf + offset, buf_size - offset, "\r\n");
    if (n < 0 || n >= buf_size - offset)
        return -1;
    offset += n;

    /* 复制 body 到缓冲区
     * memcpy 不会检查重叠，src 和 dst 不重叠时是安全的。
     * body_len 是文件大小，由 ftell() 得到。 */
    memcpy(buf + offset, body, body_len);
    offset += body_len;

    return offset;  /* 返回总字节数，即调用者 write() 应发送的字节数 */
}
