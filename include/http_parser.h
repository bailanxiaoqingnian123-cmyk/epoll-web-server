/*
 * http_parser.h — HTTP 协议解析与响应构建头文件
 *
 * 本模块负责：
 *   1. 解析 HTTP 请求行（GET /path HTTP/1.1）
 *   2. 构造 HTTP 响应（头部 + body）
 *
 * 不支持的功能（仅解析请求行，不处理请求头/请求体）：
 *   - 请求头（Host、Accept、Cookie 等）
 *   - POST 请求体
 *   - HTTP/1.0 keep-alive
 *   - chunked transfer encoding
 *   - WebSocket、HTTP/2 等
 */

#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

/**
 * HTTP 方法枚举。
 *
 * 只定义本项目用到的 3 种方法，UNKNOWN 用于识别错误或不支持的方法。
 * HTTP 协议定义了 OPTIONS、PUT、DELETE、CONNECT 等更多方法，
 * 本服务器暂不实现。
 */
typedef enum {
    HTTP_METHOD_UNKNOWN = 0, /**< 未知或不支持的方法 */
    HTTP_METHOD_GET,         /**< GET：请求服务器返回指定资源 */
    HTTP_METHOD_POST,        /**< POST：向服务器提交数据（本项目未实现处理逻辑） */
    HTTP_METHOD_HEAD,        /**< HEAD：同 GET，但服务器不返回 body（用于检查资源） */
} http_method_t;

/**
 * 解析后的 HTTP 请求结构体。
 *
 * 只包含请求行信息，不包含请求头。
 * path 和 version 以 '\0' 结尾，可直接作为字符串使用。
 */
typedef struct {
    /** 请求方法，如 GET、POST */
    http_method_t method;

    /** 请求路径（request-target），如 "/index.html"、"img/logo.png"。
     *  最大长度 255 字节，超长路径会被截断。 */
    char          path[256];

    /** 协议版本，如 "HTTP/1.1"。
     *  最大长度 15 字节。 */
    char          version[16];
} http_request_t;

/**
 * http_parse_request_line — 解析 HTTP 请求行
 *
 * 解析类似以下格式的文本：
 *   "GET /index.html HTTP/1.1\r\n"
 *   "POST /api/data HTTP/1.1\r\n"
 *
 * 实现方式：逐字符扫描，空格作为分隔符截断各字段。
 *
 * @param raw  HTTP 请求原始文本，以 '\0' 结尾。不允许为 NULL。
 * @param req  解析结果输出参数，调用前不需初始化，函数内部会清零。
 * @return 0 成功，-1 失败（raw/req 为 NULL，或请求行格式不对）
 */
int http_parse_request_line(const char *raw, http_request_t *req);

/**
 * http_build_response — 构造完整的 HTTP 响应
 *
 * 生成的响应格式（RFC 7230）：
 *   HTTP/1.1 200 OK\r\n
 *   Content-Type: text/html\r\n
 *   Content-Length: 1234\r\n
 *   \r\n
 *   <body>
 *
 * @param buf         输出缓冲区，须足够大（至少 body_len + 256 字节）
 * @param buf_size    buf 的总大小（字节），用于防止溢出
 * @param status      HTTP 状态码（200 / 404 / 500 等）
 * @param content_type Content-Type MIME 类型，如 "text/html"
 * @param body        响应体数据指针（如文件内容），不允许为 NULL
 * @param body_len    响应体字节数
 * @return            写入 buf 的总字节数（可直接作为 write() 的长度参数），
 *                    缓冲区不足或参数非法时返回 -1
 */
int http_build_response(char *buf, int buf_size, int status,
                        const char *content_type,
                        const void *body, int body_len);

#endif /* HTTP_PARSER_H */
