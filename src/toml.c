/*
 * Small TOML subset parser. Supports what our configuration needs:
 *   [sections], key = "strings", integers, floats, booleans and # comments.
 * Escape sequences in strings: \n \r \t \" \\ .
 */
#include "toml.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static void doc_add(TomlDoc *doc, char *section, char *key, char *value, TomlType type)
{
    if (doc->count == doc->capacity) {
        doc->capacity = doc->capacity ? doc->capacity * 2 : 16;
        doc->entries = xrealloc(doc->entries, doc->capacity * sizeof(*doc->entries));
    }
    doc->entries[doc->count++] = (TomlEntry){ section, key, value, type };
}

void toml_doc_init(TomlDoc *doc)
{
    memset(doc, 0, sizeof(*doc));
}

void toml_doc_free(TomlDoc *doc)
{
    for (size_t i = 0; i < doc->count; i++) {
        free(doc->entries[i].section);
        free(doc->entries[i].key);
        free(doc->entries[i].value);
    }
    free(doc->entries);
    toml_doc_init(doc);
}

static int find_entry(const TomlDoc *doc, const char *section, const char *key)
{
    for (size_t i = 0; i < doc->count; i++) {
        if (strcmp(doc->entries[i].section, section) == 0 &&
            strcmp(doc->entries[i].key, key) == 0)
            return (int)i;
    }
    return -1;
}

void toml_doc_overlay(TomlDoc *base, const TomlDoc *overlay)
{
    for (size_t i = 0; i < overlay->count; i++) {
        const TomlEntry *src = &overlay->entries[i];
        int idx = find_entry(base, src->section, src->key);
        if (idx >= 0) {
            TomlEntry *dst = &base->entries[idx];
            free(dst->value);
            dst->value = xstrdup(src->value);
            dst->type = src->type;
        } else {
            doc_add(base, xstrdup(src->section), xstrdup(src->key),
                    xstrdup(src->value), src->type);
        }
    }
}

static char *parse_quoted(const char **cursor)
{
    const char *p = *cursor;
    if (*p != '"')
        return NULL;
    p++;

    size_t cap = 32;
    size_t len = 0;
    char *out = xmalloc(cap + 1);

    while (*p && *p != '"') {
        if (len + 2 >= cap) {
            cap *= 2;
            out = xrealloc(out, cap + 1);
        }
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n':  out[len++] = '\n'; break;
            case 'r':  out[len++] = '\r'; break;
            case 't':  out[len++] = '\t'; break;
            case '"':  out[len++] = '"';  break;
            case '\\': out[len++] = '\\'; break;
            default:   out[len++] = *p;   break;
            }
            p++;
        } else {
            out[len++] = *p++;
        }
    }

    if (*p != '"') {
        free(out);
        return NULL;
    }
    *cursor = p + 1;
    out[len] = '\0';
    return out;
}

static int parse_value(const char *text, char **out_value, TomlType *out_type)
{
    const char *p = text;
    while (isspace((unsigned char)*p))
        p++;

    if (*p == '"') {
        char *value = parse_quoted(&p);
        if (!value)
            return -1;
        while (isspace((unsigned char)*p))
            p++;
        if (*p && *p != '#')
            return -1; /* trailing garbage */
        *out_value = value;
        *out_type = TOML_STRING;
        return 0;
    }

    if (strncmp(p, "true", 4) == 0 && !isalnum((unsigned char)p[4])) {
        *out_value = xstrdup("true");
        *out_type = TOML_BOOLEAN;
        return 0;
    }
    if (strncmp(p, "false", 5) == 0 && !isalnum((unsigned char)p[5])) {
        *out_value = xstrdup("false");
        *out_type = TOML_BOOLEAN;
        return 0;
    }

    errno = 0;
    char *end = NULL;
    long long integer = strtoll(p, &end, 0);
    if (end != p && errno == 0) {
        while (isspace((unsigned char)*end))
            end++;
        if (*end == '\0' || *end == '#') {
            char buf[32];
            snprintf(buf, sizeof(buf), "%lld", integer);
            *out_value = xstrdup(buf);
            *out_type = TOML_INTEGER;
            return 0;
        }
    }

    errno = 0;
    double floating = strtod(p, &end);
    if (end != p && errno == 0) {
        while (isspace((unsigned char)*end))
            end++;
        if (*end == '\0' || *end == '#') {
            char buf[64];
            snprintf(buf, sizeof(buf), "%g", floating);
            *out_value = xstrdup(buf);
            *out_type = TOML_FLOAT;
            return 0;
        }
    }

    /* Bare value: accept it as a string (lenient, matches config usage). */
    size_t end_pos = strlen(p);
    while (end_pos > 0 && isspace((unsigned char)p[end_pos - 1]))
        end_pos--;
    char *value = xmalloc(end_pos + 1);
    memcpy(value, p, end_pos);
    value[end_pos] = '\0';
    *out_value = value;
    *out_type = TOML_STRING;
    return 0;
}

int toml_parse_string(TomlDoc *doc, const char *text)
{
    char *section = xstrdup("");
    char *copy = xstrdup(text);
    char *line = strtok(copy, "\n");
    int result = 0;

    while (line) {
        char *content = str_trim(line);
        if (*content && *content != '#') {
            if (*content == '[') {
                char *close = strchr(content, ']');
                if (!close) {
                    result = -1;
                    free(content);
                    break;
                }
                *close = '\0';
                char *name = str_trim(content + 1);
                free(section);
                section = name;
            } else {
                char *eq = strchr(content, '=');
                if (!eq) {
                    result = -1;
                    free(content);
                    break;
                }
                *eq = '\0';
                char *key = str_trim(content);
                char *raw_value = str_trim(eq + 1);
                char *value = NULL;
                TomlType type = TOML_STRING;
                if (*key && parse_value(raw_value, &value, &type) == 0)
                    doc_add(doc, xstrdup(section), key, value, type);
                else
                    free(key);
                free(raw_value);
            }
        }
        free(content);
        line = strtok(NULL, "\n");
    }

    free(section);
    free(copy);
    return result;
}

int toml_parse_file(TomlDoc *doc, const char *path)
{
    size_t len = 0;
    char *text = read_file(path, &len);
    if (!text)
        return -1;
    int result = toml_parse_string(doc, text);
    free(text);
    return result;
}

const TomlEntry *toml_get(const TomlDoc *doc, const char *section, const char *key)
{
    int idx = find_entry(doc, section, key);
    return idx >= 0 ? &doc->entries[idx] : NULL;
}

const char *toml_get_str(const TomlDoc *doc, const char *section, const char *key,
                         const char *fallback)
{
    const TomlEntry *entry = toml_get(doc, section, key);
    return entry ? entry->value : fallback;
}

bool toml_get_bool(const TomlDoc *doc, const char *section, const char *key, bool fallback)
{
    const TomlEntry *entry = toml_get(doc, section, key);
    if (!entry)
        return fallback;
    if (entry->type == TOML_BOOLEAN)
        return strcmp(entry->value, "true") == 0;
    return strcasecmp(entry->value, "true") == 0 || strcmp(entry->value, "1") == 0;
}

long long toml_get_int(const TomlDoc *doc, const char *section, const char *key,
                       long long fallback)
{
    const TomlEntry *entry = toml_get(doc, section, key);
    return entry ? strtoll(entry->value, NULL, 10) : fallback;
}

double toml_get_double(const TomlDoc *doc, const char *section, const char *key,
                       double fallback)
{
    const TomlEntry *entry = toml_get(doc, section, key);
    return entry ? strtod(entry->value, NULL) : fallback;
}
