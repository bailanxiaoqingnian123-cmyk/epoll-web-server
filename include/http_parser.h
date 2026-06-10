#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

#include "epoll_server.h"
#include <stddef.h>
#include <stdint.h>

typedef enum {
    HTTP_GET,
    HTTP_POST,
    HTTP_PUT,
    HTTP_DELETE,
    HTTP_UNKNOWN
} http_method_t;

typedef enum {
    HTTP_OK               = 200,
    HTTP_BAD_REQUEST      = 400,
    HTTP_NOT_FOUND        = 404,
    HTTP_METHOD_NOT_ALLOWED = 405,
    HTTP_INTERNAL_ERROR   = 500
} http_status_t;

typedef struct {
    http_method_t method;
    char          uri[512];
    char          version[16];
    char          host[128];
    char          connection[16];
    char         *body;
    size_t        body_len;
} http_request_t;

typedef struct {
    http_status_t status;
    char          status_text[64];
    char          content_type[64];
    size_t        content_length;
    char         *body;
} http_response_t;

typedef struct {
    char    buf[BUF_SIZE];
    int     buf_len;
    int     pos;
} http_parser_ctx_t;

int  http_parse_request(const char *data, size_t len, http_request_t *req);
int  http_parse_response(const char *data, size_t len, http_response_t *resp);
void http_build_response(http_response_t *resp, char *out_buf, size_t buf_size);
void http_response_set_body(http_response_t *resp, const char *body, size_t len, const char *content_type);
void http_response_set_status(http_response_t *resp, http_status_t status);
const char *http_status_text(http_status_t status);
const char *http_method_str(http_method_t method);

#endif
