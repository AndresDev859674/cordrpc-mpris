#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "log.h"
#include "util.h"

/*
 * Keep in sync with config.toml. Embedding the defaults makes the binary
 * usable without an installed configuration file; a user config only needs
 * to contain the values it wants to override.
 */
static const char DEFAULT_CONFIG[] =
    "[global]\n"
    "debug = false\n"
    "log_level = \"WARNING\"\n"
    "poll_interval = 10\n"
    "reconnect_wait = 1\n"
    "\n"
    "[options]\n"
    "show_paused = true\n"
    "show_stopped = false\n"
    "show_time = \"elapsed\"\n"
    "upload_images = true\n"
    "image_host = \"https://uguu.se/upload.php\"\n"
    "ignore = false\n"
    "max_title_len = 64\n"
    "activity_name = \"{title} (mpris2)\"\n"
    "details = \"{title}\"\n"
    "state_playing = \"{state} {bar} {percent}%\"\n"
    "state_paused = \"{state} {bar} {percent}%\"\n"
    "state_stopped = \"{state}\"\n"
    "progress_bar = true\n"
    "progress_bar_width = 10\n"
    "progress_bar_filled = \"━\"\n"
    "progress_bar_empty = \"─\"\n"
    "progress_bar_head = \"▶\"\n"
    "large_image = \"https://placehold.co/256x256/1db954/ffffff/png?text=MPRIS\"\n"
    "large_image_text = \"{artist} | {player}\"\n"
    "large_image_mode = \"fallback\"\n"
    "\n"
    "[player.Spotify]\n"
    "ignore = true\n";

static char *resolve_user_path(const char *explicit_path)
{
    if (explicit_path && *explicit_path)
        return xstrdup(explicit_path);

    const char *env = getenv("XDG_CONFIG_HOME");
    if (env && *env) {
        size_t len = strlen(env) + strlen("/discordrp-mpris/config.toml") + 1;
        char *path = xmalloc(len);
        snprintf(path, len, "%s/discordrp-mpris/config.toml", env);
        return path;
    }

    env = getenv("HOME");
    if (env && *env) {
        size_t len = strlen(env) + strlen("/.config/discordrp-mpris/config.toml") + 1;
        char *path = xmalloc(len);
        snprintf(path, len, "%s/.config/discordrp-mpris/config.toml", env);
        return path;
    }
    return NULL;
}

static void load_from_disk(Config *config)
{
    toml_doc_free(&config->doc);
    toml_doc_init(&config->doc);
    toml_parse_string(&config->doc, DEFAULT_CONFIG);
    config->mtime = 0;

    toml_doc_free(&config->user);
    toml_doc_init(&config->user);
    if (config->path) {
        struct stat st;
        bool exists = stat(config->path, &st) == 0;
        if (exists)
            config->mtime = st.st_mtime;

        if (!exists) {
            log_message(DRP_LOG_DEBUG, "config", "No user config at %s; using defaults",
                        config->path);
        } else if (toml_parse_file(&config->user, config->path) == 0) {
            log_message(DRP_LOG_DEBUG, "config", "Loaded user config: %s", config->path);
            toml_doc_overlay(&config->doc, &config->user);
        } else {
            log_message(DRP_LOG_ERROR, "config", "Failed to parse config: %s", config->path);
        }
    }
}

int config_init(Config *config, const char *explicit_path)
{
    memset(config, 0, sizeof(*config));
    toml_doc_init(&config->doc);
    toml_doc_init(&config->user);
    config->path = resolve_user_path(explicit_path);
    load_from_disk(config);
    return 0;
}

void config_free(Config *config)
{
    toml_doc_free(&config->doc);
    toml_doc_free(&config->user);
    free(config->path);
    memset(config, 0, sizeof(*config));
}

bool config_reload(Config *config)
{
    load_from_disk(config);
    return true;
}

bool config_maybe_reload(Config *config)
{
    time_t mtime = 0;
    if (config->path) {
        struct stat st;
        if (stat(config->path, &st) == 0) {
            mtime = st.st_mtime;
        } else if (config->mtime != 0) {
            /* The config was removed: fall back to defaults. */
            log_message(DRP_LOG_INFO, "config", "Config file removed, using defaults");
            return config_reload(config);
        }
    }
    if (mtime != config->mtime) {
        log_message(DRP_LOG_INFO, "config", "Config changed, reloading");
        return config_reload(config);
    }
    return false;
}

void config_validate(const Config *config)
{
    for (size_t i = 0; i < config->user.count; i++) {
        const TomlEntry *entry = &config->user.entries[i];
        if (strcmp(entry->section, "global") == 0 || strcmp(entry->section, "options") == 0) {
            if (!toml_get(&config->doc, entry->section, entry->key)) {
                log_message(DRP_LOG_WARNING, "config",
                            "Unknown key '%s.%s' in %s (outdated config?)",
                            entry->section, entry->key, config->path ? config->path : "config");
            }
        }
    }
}

const char *config_str(const Config *config, const char *section, const char *key,
                       const char *fallback)
{
    return toml_get_str(&config->doc, section, key, fallback);
}

bool config_bool(const Config *config, const char *section, const char *key, bool fallback)
{
    return toml_get_bool(&config->doc, section, key, fallback);
}

long long config_int(const Config *config, const char *section, const char *key,
                     long long fallback)
{
    return toml_get_int(&config->doc, section, key, fallback);
}

double config_double(const Config *config, const char *section, const char *key,
                     double fallback)
{
    return toml_get_double(&config->doc, section, key, fallback);
}

const char *config_player_str(const Config *config, const char *player, const char *key,
                              const char *fallback)
{
    if (player && *player) {
        char section[512];
        snprintf(section, sizeof(section), "player.%s", player);
        const char *value = toml_get_str(&config->doc, section, key, NULL);
        if (value)
            return value;
    }
    return config_opt_str(config, key, fallback);
}

bool config_player_bool(const Config *config, const char *player, const char *key,
                        bool fallback)
{
    if (player && *player) {
        char section[512];
        snprintf(section, sizeof(section), "player.%s", player);
        const TomlEntry *entry = toml_get(&config->doc, section, key);
        if (entry)
            return toml_get_bool(&config->doc, section, key, fallback);
    }
    return config_opt_bool(config, key, fallback);
}

long long config_player_int(const Config *config, const char *player, const char *key,
                            long long fallback)
{
    if (player && *player) {
        char section[512];
        snprintf(section, sizeof(section), "player.%s", player);
        const TomlEntry *entry = toml_get(&config->doc, section, key);
        if (entry)
            return toml_get_int(&config->doc, section, key, fallback);
    }
    return config_opt_int(config, key, fallback);
}
