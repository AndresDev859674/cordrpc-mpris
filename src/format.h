#ifndef DRP_FORMAT_H
#define DRP_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *key;
    char *value;
    int weight; /* relative length when the output has to be shortened */
} Replacement;

typedef struct {
    Replacement *items;
    size_t count;
    size_t capacity;
} Replacements;

void repl_init(Replacements *replacements);
void repl_free(Replacements *replacements);
void repl_set(Replacements *replacements, const char *key, const char *value, int weight);
void repl_set_fmt(Replacements *replacements, const char *key, int weight,
                  const char *fmt, ...);
const char *repl_get(const Replacements *replacements, const char *key);
int repl_weight(const Replacements *replacements, const char *key);

/* Expands {key} placeholders. Long outputs are shortened using the weights. */
char *format_template(const Replacements *replacements, const char *template_str,
                      size_t max_chars);

/* Formats a duration given in microseconds as m:ss or h:mm:ss. */
char *format_timestamp(int64_t micros);

/* Renders a bar of `width` cells for a fraction in the range [0, 1]. */
char *format_progress_bar(double fraction, int width,
                          const char *filled, const char *empty, const char *head);
int progress_percent(double fraction);

/* Default relative weights used when shortening the details/state fields. */
int default_weight(const char *key);

#endif /* DRP_FORMAT_H */
