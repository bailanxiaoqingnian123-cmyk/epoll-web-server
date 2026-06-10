#include "http_parser.h"
#include "util.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

const char *http_method_str(http_method_t method) {
    switch (method) {
        case HTTP_GET:    return "GET";
        case HTTP_POST:   return "POST";
        case HTTP_PUT:     return "PUT";
        case HTTP_DELETE: return "DELETE";
        default:          return "UNKNOWN";
    }
}

const char *http_status_text(http_status_t status) {
    switch (status) {
        case HTTP_OK:               return "OK";
        case HTTP_BAD_REQUEST:      return "Bad Request";
        case HTTP_NOT_FOUND:        return "Not Found";
        case HTTP_METHOD_NOT_ALLOWED: return "Method Not Allowed";
        case HTTP_INTERNAL_ERROR:   return "Internal Server Error";
        default:                    return "Unknown";
    }
}

static http_method_t parse_method(const char *method_str) {
    if (strncmp(method_str, "GET", 3) == 0)    return HTTP_GET;
    if (strncmp(method_str, "POST", 4) == 0)   return HTTP_POST;
    if (strncmp(method_str, "PUT", 3) == 0)     return HTTP_PUT;
    if (strncmp(method_str, "DELETE", 6) == 0) return HTTP_DELETE;
    return HTTP_UNKNOWN;
}

int http_parse_request(const char *data, size_t len, http_request_t *req) {
    if (!data || !req) return -1;
    memset(req, 0, sizeof(*req));

    char *line_start = (char *)data;
    char *line_end   = strstr(line_start, "\r\n");
    if (!line_end) {
        line_end = strstr(line_start, "\n");
        if (!line_end) return -1;
    }
    int line_len = (int)(line_end - line_start);
    char line[1024];
    if (line_len >= (int)sizeof(line)) line_len = (int)sizeof(line) - 1;
    strncpy(line, line_start, (size_t)line_len);
    line[line_len] = '\0';

    char *method_end = strchr(line, ' ');
    if (!method_end) return -1;
    *method_end = '\0';
    req->method = parse_method(line);

    char *uri_start = method_end + 1;
    char *version_start = strchr(uri_start, ' ');
    if (!version_start) return -1;
    *version_start = '\0';
    strncpy(req->uri, strtrim(uri_start), sizeof(req->uri) - 1);

    strncpy(req->version, strtrim(version_start + 1), sizeof(req->version) - 1);

    char *header_start = line_end + (strncmp(line_end, "\r\n", 2) == 0 ? 2 : 1);
    while (header_start < data + len && header_start[0]) {
        char *next_line = strstr(header_start, "\r\n");
        if (!next_line) next_line = strstr(header_start, "\n");
        if (!next_line || next_line == header_start) break;

        int hlen = (int)(next_line - header_start);
        if (hlen >= (int)sizeof(line)) hlen = (int)sizeof(line) - 1;
        strncpy(line, header_start, (size_t)hlen);
        line[hlen] = '\0';

        char *colon = strchr(line, ':');
        if (colon) {
            *colon = '\0';
            char *key   = strtrim(line);
            char *value = strtrim(colon + 1);
            if (strcasecmp(key, "Host") == 0) {
                strncpy(req->host, value, sizeof(req->host) - 1);
            } else if (strcasecmp(key, "Connection") == 0) {
                strncpy(req->connection, value, sizeof(req->connection) - 1);
            }
        }
        header_start = next_line + (strncmp(next_line, "\r\n", 2) == 0 ? 2 : 1);
    }

    if (req->method == HTTP_POST || req->method == HTTP_PUT) {
        char *body_start = strstr(header_start, "\r\n\r\n");
        if (!body_start) body_start = strstr(header_start, "\n\n");
        if (body_start) {
            req->body = body_start + (strncmp(body_start, "\r\n\r\n", 4) == 0 ? 4 : 2);
            req->body_len = (size_t)((data + len) - req->body);
        }
    }

    return 0;
}

void http_response_set_status(http_response_t *resp, http_status_t status) {
    if (!resp) return;
    resp->status = status;
    strncpy(resp->status_text, http_status_text(status), sizeof(resp->status_text) - 1);
}

void http_response_set_body(http_response_t *resp, const char *body, size_t len, const char *content_type) {
    if (!resp) return;
    resp->body          = (char *)body;
    resp->content_length = len;
    if (content_type) {
        strncpy(resp->content_type, content_type, sizeof(resp->content_type) - 1);
    }
}

void http_build_response(http_response_t *resp, char *out_buf, size_t buf_size) {
    if (!resp || !out_buf) return;

    int offset = snprintf(out_buf, buf_size,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: keep-alive\r\n"
        "Server: EpollServer/1.0\r\n"
        "\r\n",
        resp->status,
        resp->status_text,
        resp->content_type[0] ? resp->content_type : "text/plain",
        resp->content_length);

    if (resp->body && resp->content_length > 0 && (size_t)offset < buf_size) {
        size_t remaining = buf_size - (size_t)offset;
        size_t copy_len = resp->content_length < remaining ? resp->content_length : remaining - 1;
        memcpy(out_buf + offset, resp->body, copy_len);
        offset += (int)copy_len;
        out_buf[offset] = '\0';
    }
}
