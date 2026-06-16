#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "http_parser.h"

/* 从一段 HTTP 文本里解析"请求行"
 * raw : 类似 "GET /index.html HTTP/1.1\r\n..."
 * req : 解析结果
 * 成功返回 0，失败返回 -1
 */
 int http_parse_request_line(const char *raw, http_request_t *req)
 {
    int i = 0, j = 0;
    char *p = raw;

    if (raw == NULL || req == NULL) {
        return -1;
    }

    memset(req, 0, sizeof(*req));

    while (p[i] != ' ' && p[i] != '\0') {
        i++;
    }
    if (p[i] == '\0') return -1;
        i++;

    j = 0;
    while (p[i] != ' ' && p[i] != '\0' && j < sizeof(req->path) - 1) {
        req->path[j++] = p[i++];
    }
    req->path[j] = '\0';
    if (p[i] == '\0') return -1;
        i++;

    j = 0;
    while (p[i] != '\r' && p[i] != '\0' && j < sizeof(req->version) - 1) {
        req->version[j++] = p[i++];
    }
    req->version[j] = '\0';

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

static const char *get_status_string(int status)
{
    switch (status)
    {
        case 200: return "OK";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default: return "Unknown";
    }
}

 /* 构造 HTTP 响应
  * buf           : 输出缓冲区
  * buf_size      : 输出缓冲区大小
  * status        : HTTP 状态码（200、404、500 等）
  * content_type  : Content-Type 头（"text/html"、"image/png" 等）
  * body          : 响应体（文件内容）
  * body_len      : 响应体长度
  * 成功返回写入的字节数，失败返回 -1
  */
 int http_build_response(char *buf, int buf_size, int status, const char *content_type, const void *body, int body_len)
 {
    int offset = 0, n = 0;
    
    n = snprintf(buf + offset, buf_size - offset, "HTTP/1.1 %d %s\r\n", status, get_status_string(status));
    offset += n;
    n = snprintf(buf + offset, buf_size - offset, "Content-Type: %s\r\n", content_type);
    offset += n;
    n = snprintf(buf + offset, buf_size - offset, "Content-Length: %d\r\n", body_len);
    offset += n;
    n = snprintf(buf + offset, buf_size - offset, "\r\n");
    offset += n;

    memcpy(buf + offset, body, body_len);
    offset += body_len;

    return offset;
 }


