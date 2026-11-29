#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void *xmalloc(size_t size)
{
    void *ptr = malloc(size ? size : 1);
    if (!ptr) {
        fputs("fatal: out of memory\n", stderr);
        abort();
    }
    return ptr;
}

void *xcalloc(size_t count, size_t size)
{
    void *ptr = calloc(count ? count : 1, size ? size : 1);
    if (!ptr) {
        fputs("fatal: out of memory\n", stderr);
        abort();
    }
    return ptr;
}

void *xrealloc(void *ptr, size_t size)
{
    void *new_ptr = realloc(ptr, size ? size : 1);
    if (!new_ptr) {
        fputs("fatal: out of memory\n", stderr);
        abort();
    }
    return new_ptr;
}

char *xstrdup(const char *str)
{
    size_t len = strlen(str);
    char *copy = xmalloc(len + 1);
    memcpy(copy, str, len + 1);
    return copy;
}

char *str_trim(const char *str)
{
    const char *start = str;
    const char *end = str + strlen(str);

    while (start < end && isspace((unsigned char)*start))
        start++;
    while (end > start && isspace((unsigned char)end[-1]))
        end--;

    size_t len = (size_t)(end - start);
    char *out = xmalloc(len + 1);
    memcpy(out, start, len);
    out[len] = '\0';
    return out;
}

bool str_starts_with(const char *str, const char *prefix)
{
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

bool str_iequals(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

char *str_replace_char(const char *str, char from, char to)
{
    char *out = xstrdup(str);
    for (char *p = out; *p; p++) {
        if (*p == from)
            *p = to;
    }
    return out;
}

char *read_file(const char *path, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return NULL;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long size = ftell(fp);
    if (size < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }

    char *buf = xmalloc((size_t)size + 1);
    size_t len = fread(buf, 1, (size_t)size, fp);
    bool failed = ferror(fp) != 0;
    fclose(fp);
    if (failed) {
        free(buf);
        return NULL;
    }

    buf[len] = '\0';
    if (out_len)
        *out_len = len;
    return buf;
}

size_t utf8_len(const char *str)
{
    size_t count = 0;
    const unsigned char *p = (const unsigned char *)str;

    while (*p) {
        unsigned char c = *p;
        size_t seq = 1;
        if ((c & 0xE0) == 0xC0)
            seq = 2;
        else if ((c & 0xF0) == 0xE0)
            seq = 3;
        else if ((c & 0xF8) == 0xF0)
            seq = 4;

        size_t i = 1;
        while (i < seq && p[i] && (p[i] & 0xC0) == 0x80)
            i++;
        p += i;
        count++;
    }
    return count;
}

char *utf8_shorten(const char *str, size_t max_chars)
{
    if (utf8_len(str) <= max_chars)
        return xstrdup(str);

    if (max_chars == 0)
        return xstrdup("");

    /* Reserve one character for the ellipsis. */
    size_t keep = max_chars - 1;
    const unsigned char *p = (const unsigned char *)str;
    size_t chars = 0;
    while (*p && chars < keep) {
        unsigned char c = *p;
        size_t seq = 1;
        if ((c & 0xE0) == 0xC0)
            seq = 2;
        else if ((c & 0xF0) == 0xE0)
            seq = 3;
        else if ((c & 0xF8) == 0xF0)
            seq = 4;

        size_t i = 1;
        while (i < seq && p[i] && (p[i] & 0xC0) == 0x80)
            i++;
        p += i;
        chars++;
    }

    size_t prefix_len = (size_t)(p - (const unsigned char *)str);
    /* U+2026 HORIZONTAL ELLIPSIS in UTF-8. */
    const char ellipsis[] = "\xE2\x80\xA6";
    size_t total = prefix_len + sizeof(ellipsis) - 1;
    char *out = xmalloc(total + 1);
    memcpy(out, str, prefix_len);
    memcpy(out + prefix_len, ellipsis, sizeof(ellipsis) - 1);
    out[total] = '\0';
    return out;
}

int64_t now_millis(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void sleep_seconds(double seconds)
{
    if (seconds <= 0)
        return;

    struct timespec req = {
        .tv_sec = (time_t)seconds,
        .tv_nsec = (long)((seconds - (double)(time_t)seconds) * 1e9),
    };
    while (nanosleep(&req, &req) == -1 && errno == EINTR)
        ;
}
