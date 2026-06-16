#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

/* HTTP 方法枚举 */
typedef enum {
    HTTP_METHOD_UNKNOWN = 0,
    HTTP_METHOD_GET,
    HTTP_METHOD_POST,
    HTTP_METHOD_HEAD,
} http_method_t;

/* 解析后的 HTTP 请求 */
typedef struct {
    http_method_t method;                /* 请求方法 */
    char          path[256];             /* 请求路径，如 /index.html */
    char          version[16];           /* 协议版本，如 HTTP/1.1 */
} http_request_t;

/* 从一段 HTTP 文本里解析"请求行"
 * raw : 类似 "GET /index.html HTTP/1.1\r\n..."
 * req : 解析结果
 * 成功返回 0，失败返回 -1
 */
int http_parse_request_line(const char *raw, http_request_t *req);

/* 构造 HTTP 响应
 * buf           : 输出缓冲区
 * buf_size      : 输出缓冲区大小
 * status        : HTTP 状态码（200、404、500 等）
 * content_type  : Content-Type 头（"text/html"、"image/png" 等）
 * body          : 响应体（文件内容）
 * body_len      : 响应体长度
 * 成功返回写入的字节数，失败返回 -1
 */
int http_build_response(char *buf, int buf_size, int status,
                        const char *content_type,
                        const void *body, int body_len);

#endif
