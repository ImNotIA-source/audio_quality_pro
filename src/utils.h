/*
 * utils.h
 */
#ifndef UTILS_H
#define UTILS_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>  /* _stricmp */

char  *strilower(char *dst, const char *src, size_t dst_size);
bool   is_lossy_extension(const char *ext);
void   truncate_path(char *buf, size_t size, const char *path);
int    collect_files(const char *path, char results[MAX_FILES][MAX_PATH_LEN]);

#endif /* UTILS_H */
