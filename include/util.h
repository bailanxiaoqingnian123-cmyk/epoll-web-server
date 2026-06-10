#ifndef UTIL_H
#define UTIL_H

#include <stdbool.h>
#include <stddef.h>

char *strtrim(char *str);
bool  starts_with(const char *str, const char *prefix);
bool  ends_with(const char *str, const char *suffix);
void  to_lowercase(char *str);
int   urldecode(const char *src, char *dest, size_t dest_size);
int   hex_to_int(char c);
void  get_mime_type(const char *path, char *mime_type, size_t size);
void  get_file_ext(const char *path, char *ext, size_t size);
long  get_file_size(const char *filepath);
int   read_file(const char *filepath, char **buf, size_t *size);

#endif
