#ifndef DRP_TOML_H
#define DRP_TOML_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    TOML_STRING = 0,
    TOML_INTEGER,
    TOML_FLOAT,
    TOML_BOOLEAN,
} TomlType;

typedef struct {
    char *section;
    char *key;
    char *value; /* normalized textual representation */
    TomlType type;
} TomlEntry;

typedef struct {
    TomlEntry *entries;
    size_t count;
    size_t capacity;
} TomlDoc;

void toml_doc_init(TomlDoc *doc);
void toml_doc_free(TomlDoc *doc);

/* Parses TOML text. Returns 0 on success, -1 on a syntax error. */
int toml_parse_string(TomlDoc *doc, const char *text);
int toml_parse_file(TomlDoc *doc, const char *path);

/* Overwrites or adds every entry from overlay into base. */
void toml_doc_overlay(TomlDoc *base, const TomlDoc *overlay);

const TomlEntry *toml_get(const TomlDoc *doc, const char *section, const char *key);
const char *toml_get_str(const TomlDoc *doc, const char *section, const char *key,
                         const char *fallback);
bool toml_get_bool(const TomlDoc *doc, const char *section, const char *key, bool fallback);
long long toml_get_int(const TomlDoc *doc, const char *section, const char *key,
                       long long fallback);
double toml_get_double(const TomlDoc *doc, const char *section, const char *key,
                       double fallback);

#endif /* DRP_TOML_H */
