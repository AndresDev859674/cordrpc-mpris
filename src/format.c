#include "format.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} StringBuilder;

static void sb_init(StringBuilder *sb)
{
    sb->capacity = 128;
    sb->data = xmalloc(sb->capacity);
    sb->data[0] = '\0';
    sb->length = 0;
}

static void sb_grow(StringBuilder *sb, size_t extra)
{
    if (sb->length + extra + 1 <= sb->capacity)
        return;
    while (sb->length + extra + 1 > sb->capacity)
        sb->capacity *= 2;
    sb->data = xrealloc(sb->data, sb->capacity);
}

static void sb_append(StringBuilder *sb, const char *text)
{
    size_t len = strlen(text);
    sb_grow(sb, len);
    memcpy(sb->data + sb->length, text, len);
    sb->length += len;
    sb->data[sb->length] = '\0';
}

static void sb_append_n(StringBuilder *sb, const char *text, size_t len)
{
    sb_grow(sb, len);
    memcpy(sb->data + sb->length, text, len);
    sb->length += len;
    sb->data[sb->length] = '\0';
}

static char *sb_take(StringBuilder *sb)
{
    sb->data[sb->length] = '\0';
    char *result = sb->data;
    sb->data = NULL;
    sb->length = sb->capacity = 0;
    return result;
}

void repl_init(Replacements *replacements)
{
    memset(replacements, 0, sizeof(*replacements));
}

void repl_free(Replacements *replacements)
{
    for (size_t i = 0; i < replacements->count; i++) {
        free(replacements->items[i].key);
        free(replacements->items[i].value);
    }
    free(replacements->items);
    repl_init(replacements);
}

static Replacement *repl_find(Replacements *replacements, const char *key)
{
    for (size_t i = 0; i < replacements->count; i++) {
        if (strcmp(replacements->items[i].key, key) == 0)
            return &replacements->items[i];
    }
    return NULL;
}

void repl_set(Replacements *replacements, const char *key, const char *value, int weight)
{
    if (!key || !value)
        return;
    Replacement *existing = repl_find(replacements, key);
    if (existing) {
        free(existing->value);
        existing->value = xstrdup(value);
        existing->weight = weight;
        return;
    }
    if (replacements->count == replacements->capacity) {
        replacements->capacity = replacements->capacity ? replacements->capacity * 2 : 16;
        replacements->items = xrealloc(replacements->items,
                                       replacements->capacity * sizeof(*replacements->items));
    }
    replacements->items[replacements->count++] =
        (Replacement){ xstrdup(key), xstrdup(value), weight };
}

void repl_set_fmt(Replacements *replacements, const char *key, int weight,
                  const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (needed < 0) {
        va_end(args);
        return;
    }
    char *buf = xmalloc((size_t)needed + 1);
    vsnprintf(buf, (size_t)needed + 1, fmt, args);
    va_end(args);
    repl_set(replacements, key, buf, weight);
    free(buf);
}

const char *repl_get(const Replacements *replacements, const char *key)
{
    const Replacement *found = repl_find((Replacements *)replacements, key);
    return found ? found->value : NULL;
}

int repl_weight(const Replacements *replacements, const char *key)
{
    const Replacement *found = repl_find((Replacements *)replacements, key);
    return found ? found->weight : 1;
}

int default_weight(const char *key)
{
    if (strcmp(key, "title") == 0 || strcmp(key, "xesam_title") == 0)
        return 4;
    if (strcmp(key, "artist") == 0 || strcmp(key, "album") == 0 ||
        strcmp(key, "xesam_album") == 0)
        return 2;
    return 1;
}

static void substitute(const Replacements *replacements, const char *template_str,
                       double factor, StringBuilder *out)
{
    const char *p = template_str;
    while (*p) {
        if (*p == '{') {
            if (p[1] == '{') {
                sb_append_n(out, "{", 1);
                p += 2;
                continue;
            }
            const char *close = strchr(p + 1, '}');
            if (!close) {
                sb_append_n(out, "{", 1);
                p++;
                continue;
            }
            size_t key_len = (size_t)(close - (p + 1));
            char *key = xmalloc(key_len + 1);
            memcpy(key, p + 1, key_len);
            key[key_len] = '\0';

            const char *value = repl_get(replacements, key);
            if (value) {
                if (factor >= 0) {
                    double allowance = (double)repl_weight(replacements, key) * factor;
                    size_t limit = allowance > 0 ? (size_t)allowance : 0;
                    char *shortened = utf8_shorten(value, limit);
                    sb_append(out, shortened);
                    free(shortened);
                } else {
                    sb_append(out, value);
                }
            }
            free(key);
            p = close + 1;
            continue;
        }
        if (*p == '}' && p[1] == '}') {
            sb_append_n(out, "}", 1);
            p += 2;
            continue;
        }
        sb_append_n(out, p, 1);
        p++;
    }
}

static void measure_template(const Replacements *replacements, const char *template_str,
                             size_t *fixed_chars, double *total_weight)
{
    *fixed_chars = utf8_len(template_str);
    *total_weight = 0.0;

    const char *p = template_str;
    while ((p = strchr(p, '{')) != NULL) {
        if (p[1] == '{') {
            p += 2;
            continue;
        }
        const char *close = strchr(p + 1, '}');
        if (!close)
            break;
        size_t key_len = (size_t)(close - (p + 1));
        char *key = xmalloc(key_len + 1);
        memcpy(key, p + 1, key_len);
        key[key_len] = '\0';
        if (repl_get(replacements, key)) {
            *fixed_chars -= 2 + utf8_len(key);
            *total_weight += (double)repl_weight(replacements, key);
        }
        free(key);
        p = close + 1;
    }
}

char *format_template(const Replacements *replacements, const char *template_str,
                      size_t max_chars)
{
    StringBuilder out;
    sb_init(&out);
    substitute(replacements, template_str, -1, &out);
    char *result = sb_take(&out);

    if (utf8_len(result) <= max_chars)
        return result;
    free(result);

    size_t fixed_chars = 0;
    double total_weight = 0.0;
    measure_template(replacements, template_str, &fixed_chars, &total_weight);
    double factor = total_weight > 0
        ? ((double)max_chars - (double)fixed_chars) / total_weight : 0.0;
    if (factor < 0)
        factor = 0.0;

    sb_init(&out);
    substitute(replacements, template_str, factor, &out);
    result = sb_take(&out);

    if (utf8_len(result) > max_chars) {
        char *truncated = utf8_shorten(result, max_chars);
        free(result);
        result = truncated;
    }
    return result;
}

char *format_timestamp(int64_t micros)
{
    int64_t secs = micros / 1000000;
    if (secs < 0)
        secs = 0;
    int64_t mins = secs / 60;
    secs %= 60;
    int64_t hours = mins / 60;
    mins %= 60;

    char buf[64];
    if (hours > 0)
        snprintf(buf, sizeof(buf), "%lld:%02lld:%02lld",
                 (long long)hours, (long long)mins, (long long)secs);
    else
        snprintf(buf, sizeof(buf), "%lld:%02lld", (long long)mins, (long long)secs);
    return xstrdup(buf);
}

char *format_progress_bar(double fraction, int width,
                          const char *filled, const char *empty, const char *head)
{
    if (width < 0)
        width = 0;
    if (fraction < 0)
        fraction = 0;
    if (fraction > 1)
        fraction = 1;

    int count = (int)(fraction * (double)width);
    bool show_head = fraction > 0 && fraction < 1 && width > 0;

    StringBuilder sb;
    sb_init(&sb);
    for (int i = 0; i < width; i++) {
        if (i < count || (count >= width && fraction >= 1))
            sb_append(&sb, filled);
        else if (show_head && i == count)
            sb_append(&sb, head);
        else
            sb_append(&sb, empty);
    }
    return sb_take(&sb);
}

int progress_percent(double fraction)
{
    if (fraction < 0)
        fraction = 0;
    if (fraction > 1)
        fraction = 1;
    int percent = (int)(fraction * 100.0 + 0.5);
    return percent > 100 ? 100 : percent;
}
