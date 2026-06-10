#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>

static const char *default_mime = "application/octet-stream";

static struct {
    const char *ext;
    const char *mime;
} mime_table[] = {
    {".html", "text/html"},
    {".htm",  "text/html"},
    {".css",  "text/css"},
    {".js",   "application/javascript"},
    {".json", "application/json"},
    {".xml",  "application/xml"},
    {".txt",  "text/plain"},
    {".png",  "image/png"},
    {".jpg",  "image/jpeg"},
    {".jpeg", "image/jpeg"},
    {".gif",  "image/gif"},
    {".ico",  "image/x-icon"},
    {".svg",  "image/svg+xml"},
    {".pdf",  "application/pdf"},
    {".zip",  "application/zip"},
    {".gz",   "application/gzip"},
    {".tar",  "application/x-tar"},
    {".mp4",  "video/mp4"},
    {".mp3",  "audio/mpeg"},
    {".wav",  "audio/wav"},
    {NULL,    NULL}
};

char *strtrim(char *str) {
    if (!str) return NULL;
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    *(end + 1) = '\0';
    return str;
}

bool starts_with(const char *str, const char *prefix) {
    if (!str || !prefix) return false;
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

bool ends_with(const char *str, const char *suffix) {
    if (!str || !suffix) return false;
    size_t slen = strlen(str);
    size_t plen = strlen(suffix);
    if (plen > slen) return false;
    return strcmp(str + slen - plen, suffix) == 0;
}

void to_lowercase(char *str) {
    if (!str) return;
    for (; *str; str++) *str = tolower((unsigned char)*str);
}

int hex_to_int(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int urldecode(const char *src, char *dest, size_t dest_size) {
    size_t di = 0;
    while (*src && di < dest_size - 1) {
        if (*src == '%') {
            if (*(src + 1) && *(src + 2)) {
                int hi = hex_to_int(*(src + 1));
                int lo = hex_to_int(*(src + 2));
                if (hi >= 0 && lo >= 0) {
                    dest[di++] = (hi << 4) | lo;
                    src += 3;
                    continue;
                }
            }
        } else if (*src == '+') {
            dest[di++] = ' ';
            src++;
            continue;
        }
        dest[di++] = *src++;
    }
    dest[di] = '\0';
    return (int)di;
}

void get_mime_type(const char *path, char *mime_type, size_t size) {
    const char *ext = strrchr(path, '.');
    if (!ext) {
        snprintf(mime_type, size, "%s", default_mime);
        return;
    }
    for (int i = 0; mime_table[i].ext; i++) {
        if (strcasecmp(ext, mime_table[i].ext) == 0) {
            snprintf(mime_type, size, "%s", mime_table[i].mime);
            return;
        }
    }
    snprintf(mime_type, size, "%s", default_mime);
}

void get_file_ext(const char *path, char *ext, size_t size) {
    const char *dot = strrchr(path, '.');
    if (dot && dot != path) {
        snprintf(ext, size, "%s", dot);
    } else {
        ext[0] = '\0';
    }
}

long get_file_size(const char *filepath) {
    struct stat st;
    if (stat(filepath, &st) < 0) return -1;
    return (long)st.st_size;
}

int read_file(const char *filepath, char **buf, size_t *size) {
    FILE *fp = fopen(filepath, "rb");
    if (!fp) return -1;
    long fsize = get_file_size(filepath);
    if (fsize < 0) {
        fclose(fp);
        return -1;
    }
    char *data = malloc((size_t)fsize + 1);
    if (!data) {
        fclose(fp);
        return -1;
    }
    size_t read_bytes = fread(data, 1, (size_t)fsize, fp);
    fclose(fp);
    data[read_bytes] = '\0';
    *buf = data;
    *size = read_bytes;
    return 0;
}
