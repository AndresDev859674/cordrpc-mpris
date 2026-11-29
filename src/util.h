#ifndef DRP_UTIL_H
#define DRP_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *ptr, size_t size);
char *xstrdup(const char *str);

/* Returns a newly allocated, trimmed copy of str. */
char *str_trim(const char *str);
bool str_starts_with(const char *str, const char *prefix);
bool str_iequals(const char *a, const char *b);
char *str_replace_char(const char *str, char from, char to);

/* Reads an entire file into a NUL-terminated buffer. Returns NULL on error. */
char *read_file(const char *path, size_t *out_len);

/* UTF-8 aware helpers (invalid sequences are treated as single bytes). */
size_t utf8_len(const char *str);
/* Returns a copy shortened to at most max_chars code points, using U+2026. */
char *utf8_shorten(const char *str, size_t max_chars);

/* Current wall clock time in milliseconds. */
int64_t now_millis(void);
void sleep_seconds(double seconds);

#endif /* DRP_UTIL_H */
