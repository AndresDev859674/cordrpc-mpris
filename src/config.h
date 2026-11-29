#ifndef DRP_CONFIG_H
#define DRP_CONFIG_H

#include <stdbool.h>
#include <time.h>

#include "toml.h"

typedef struct {
    TomlDoc doc;      /* defaults overlaid with the user config */
    TomlDoc user;     /* user config only (used for validation warnings) */
    char *path;       /* resolved user config path, NULL when using defaults */
    time_t mtime;
} Config;

/* Loads built-in defaults and, if present, the user configuration. */
int config_init(Config *config, const char *explicit_path);
void config_free(Config *config);

/* Reloads from disk and returns true when something changed. */
bool config_reload(Config *config);
bool config_maybe_reload(Config *config);

/* Warns about keys that are no longer recognized. */
void config_validate(const Config *config);

const char *config_str(const Config *config, const char *section, const char *key,
                       const char *fallback);
bool config_bool(const Config *config, const char *section, const char *key, bool fallback);
long long config_int(const Config *config, const char *section, const char *key,
                     long long fallback);
double config_double(const Config *config, const char *section, const char *key,
                     double fallback);

/* Shortcuts into the [global] and [options] tables. */
#define config_global_str(c, k, d)  config_str((c), "global", (k), (d))
#define config_global_bool(c, k, d) config_bool((c), "global", (k), (d))
#define config_global_int(c, k, d)  config_int((c), "global", (k), (d))
#define config_opt_str(c, k, d)     config_str((c), "options", (k), (d))
#define config_opt_bool(c, k, d)    config_bool((c), "options", (k), (d))
#define config_opt_int(c, k, d)     config_int((c), "options", (k), (d))

/* Player settings fall back to [options] and then to the given default. */
const char *config_player_str(const Config *config, const char *player, const char *key,
                              const char *fallback);
bool config_player_bool(const Config *config, const char *player, const char *key,
                        bool fallback);
long long config_player_int(const Config *config, const char *player, const char *key,
                            long long fallback);

#endif /* DRP_CONFIG_H */
