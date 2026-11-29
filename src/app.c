#include "app.h"

#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "format.h"
#include "image.h"
#include "log.h"
#include "util.h"

static volatile sig_atomic_t stop_requested = 0;

/* Sleep in small steps so SIGINT/SIGTERM is handled promptly. */
static void app_sleep(double seconds)
{
    while (seconds > 0 && !app_stop_requested()) {
        double step = seconds > 0.5 ? 0.5 : seconds;
        sleep_seconds(step);
        seconds -= step;
    }
}

void app_request_stop(void)
{
    stop_requested = 1;
}

bool app_stop_requested(void)
{
    return stop_requested != 0;
}

typedef struct {
    const char *name;
    const char *icon;
} PlayerIcon;

static const PlayerIcon PLAYER_ICONS[] = {
    { "Clementine", "clementine" },
    { "Media Player Classic Qute Theater", "mpc-qt" },
    { "mpv", "mpv" },
    { "Music Player Daemon", "mpd" },
    { "VLC media player", "vlc" },
    { "SMPlayer", "smplayer" },
    { "Lollypop", "lollypop" },
    { "Mozilla Firefox", "firefox" },
};

static const char *player_icon(const char *name)
{
    for (size_t i = 0; i < sizeof(PLAYER_ICONS) / sizeof(PLAYER_ICONS[0]); i++) {
        if (strcmp(name, PLAYER_ICONS[i].name) == 0)
            return PLAYER_ICONS[i].icon;
    }
    return NULL;
}

static bool contains_ci(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !*needle)
        return false;
    for (; *haystack; haystack++) {
        const char *h = haystack;
        const char *n = needle;
        while (*h && *n &&
               tolower((unsigned char)*h) == tolower((unsigned char)*n)) {
            h++;
            n++;
        }
        if (!*n)
            return true;
    }
    return false;
}

/* MPRIS Identity is localized (e.g. "Reproductor multimedia VLC"), so use a
   stable display name for known players in presence text. playerctld proxies
   the active player, so match the Identity as well as the bus name. */
static const char *player_display_name(const Player *player)
{
    static const struct {
        const char *bus_token;
        const char *display;
    } names[] = {
        { ".vlc", "VLC Media Player" },
        { ".mpv", "mpv" },
        { ".firefox", "Firefox" },
        { ".clementine", "Clementine" },
        { ".mpd", "Music Player Daemon" },
        { ".smplayer", "SMPlayer" },
        { ".lollypop", "Lollypop" },
        { ".spotify", "Spotify" },
    };

    if (player && player->bus_name) {
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            if (strstr(player->bus_name, names[i].bus_token))
                return names[i].display;
        }
    }
    if (player && player->name) {
        if (contains_ci(player->name, "vlc"))
            return "VLC Media Player";
        if (contains_ci(player->name, "mpv"))
            return "mpv";
        if (contains_ci(player->name, "firefox"))
            return "Firefox";
        if (contains_ci(player->name, "clementine"))
            return "Clementine";
        if (contains_ci(player->name, "smplayer"))
            return "SMPlayer";
        if (contains_ci(player->name, "lollypop"))
            return "Lollypop";
        if (contains_ci(player->name, "spotify"))
            return "Spotify";
    }
    return (player && player->name && *player->name) ? player->name : "Unknown";
}

void app_init(App *app, Config *config, Mpris *mpris, Discord *discord)
{
    memset(app, 0, sizeof(*app));
    app->config = config;
    app->mpris = mpris;
    app->discord = discord;
}

void app_free(App *app)
{
    free(app->active_bus_name);
    free(app->last_activity);
    memset(app, 0, sizeof(*app));
}

static const Player *find_by_bus_name(const Player *players, size_t count, const char *bus_name)
{
    if (!bus_name)
        return NULL;
    for (size_t i = 0; i < count; i++) {
        if (strcmp(players[i].bus_name, bus_name) == 0)
            return &players[i];
    }
    return NULL;
}

/* Picks the player to display: playing first, then paused, and finally a
 * previously active player that is now stopped (if configured). The last
 * active player wins within each group. */
static const Player *select_player(App *app, const Player *players, size_t count)
{
    Config *config = app->config;

    if (app->active_bus_name &&
        !find_by_bus_name(players, count, app->active_bus_name)) {
        log_message(DRP_LOG_INFO, "app", "Player '%s' lost", app->active_bus_name);
        free(app->active_bus_name);
        app->active_bus_name = NULL;
    }

    const PlaybackStatus groups[] = { PLAYBACK_PLAYING, PLAYBACK_PAUSED };
    for (size_t g = 0; g < sizeof(groups) / sizeof(groups[0]); g++) {
        const Player *active = find_by_bus_name(players, count, app->active_bus_name);
        for (int pass = 0; pass < 2; pass++) {
            for (size_t i = 0; i < count; i++) {
                const Player *player = &players[i];
                if (player->status != groups[g])
                    continue;
                bool is_active = (player == active);
                if ((pass == 0) != is_active)
                    continue;
                if (config_player_bool(config, player->name, "ignore", false))
                    continue;
                if (groups[g] == PLAYBACK_PAUSED &&
                    !config_player_bool(config, player->name, "show_paused", true))
                    continue;
                return player;
            }
        }
    }

    const Player *active = find_by_bus_name(players, count, app->active_bus_name);
    if (active && config_player_bool(config, active->name, "show_stopped", false))
        return active;
    return NULL;
}

/* Accepts an http(s) URL, an existing local file, or a Discord asset key. */
static char *resolve_image_value(const char *value)
{
    if (!value || !*value)
        return NULL;
    if (str_starts_with(value, "http://") || str_starts_with(value, "https://") ||
        str_starts_with(value, "file://"))
        return xstrdup(value);

    char *absolute = realpath(value, NULL);
    if (!absolute)
        return xstrdup(value); /* Discord asset key, e.g. "playing" */

    size_t length = strlen(absolute) + strlen("file://") + 1;
    char *url = xmalloc(length);
    snprintf(url, length, "file://%s", absolute);
    free(absolute);
    return url;
}

static void add_assets(cJSON *activity, const char *player_name, const Player *player,
                       const Metadata *metadata, const Config *config,
                       const char *large_text)
{
    cJSON *assets = cJSON_AddObjectToObject(activity, "assets");
    const char *state_lower = playback_status_lower(player->status);
    const char *large_image = NULL;
    char *override_image = NULL;
    char *uploaded_art = NULL;

    const char *mode = config_player_str(config, player_name, "large_image_mode", "fallback");
    bool force_override = strcmp(mode, "override") == 0 || strcmp(mode, "force") == 0;

    /* Cover art wins by default; MPRIS/large_image is only a fallback. */
    if (!force_override && metadata->art_url && *metadata->art_url) {
        bool remote = str_starts_with(metadata->art_url, "http://") ||
                      str_starts_with(metadata->art_url, "https://");
        bool upload = config_player_bool(config, player_name, "upload_images", true);
        if (remote && !upload) {
            large_image = metadata->art_url;
        } else if (upload) {
            uploaded_art = image_upload(config, metadata->art_url);
            large_image = uploaded_art;
        } else {
            log_message(DRP_LOG_DEBUG, "app",
                        "Local cover art ignored; enable upload_images to show it");
        }
    }

    const char *override = config_player_str(config, player_name, "large_image", NULL);
    if (override && *override && (force_override || !large_image)) {
        char *resolved = resolve_image_value(override);
        if (resolved && str_starts_with(resolved, "file://")) {
            override_image = image_upload(config, resolved);
            free(resolved);
        } else {
            override_image = resolved;
        }
        if (override_image)
            large_image = override_image;
    }

    if (!large_image) {
        const char *icon = player_icon(player_name);
        large_image = icon ? icon : state_lower;
    }
    cJSON_AddStringToObject(assets, "large_image", large_image);
    cJSON_AddStringToObject(assets, "large_text", large_text ? large_text : "");
    free(override_image);
    free(uploaded_art);
}

static cJSON *build_activity(App *app, const Player *player, const Metadata *metadata,
                             int64_t position_us, bool has_position)
{
    Config *config = app->config;
    Replacements replacements;
    repl_init(&replacements);

    for (size_t i = 0; i < metadata->count; i++)
        repl_set(&replacements, metadata->keys[i], metadata->values[i],
                 default_weight(metadata->keys[i]));

    long long max_title = config_player_int(config, player->name, "max_title_len", 64);
    char *title = max_title > 0 ? utf8_shorten(metadata->title, (size_t)max_title)
                                : xstrdup(metadata->title);
    repl_set(&replacements, "title", title, 4);
    repl_set(&replacements, "xesam_title", title, 4);
    repl_set(&replacements, "artist", metadata->artist, 2);
    repl_set(&replacements, "albumArtist", metadata->album_artist, 2);
    repl_set(&replacements, "album", metadata->album, 2);
    repl_set(&replacements, "xesam_album", metadata->album, 2);
    free(title);

    char *position_text = has_position ? format_timestamp(position_us) : xstrdup("N/A");
    char *length_text = metadata->length_us > 0
        ? format_timestamp(metadata->length_us) : xstrdup("N/A");
    repl_set(&replacements, "position", position_text, 1);
    repl_set(&replacements, "length", length_text, 1);
    repl_set(&replacements, "player", player_display_name(player), 1);
    repl_set(&replacements, "state", playback_status_name(player->status), 1);
    free(position_text);
    free(length_text);

    bool have_progress = has_position && metadata->length_us > 0;
    double fraction = have_progress
        ? (double)position_us / (double)metadata->length_us : 0.0;
    if (fraction < 0)
        fraction = 0;
    if (fraction > 1)
        fraction = 1;

    if (config_player_bool(config, player->name, "progress_bar", true)) {
        int width = (int)config_player_int(config, player->name, "progress_bar_width", 20);
        if (width < 1)
            width = 20;
        const char *filled = config_player_str(config, player->name,
                                               "progress_bar_filled", "#");
        const char *empty = config_player_str(config, player->name,
                                              "progress_bar_empty", "-");
        const char *head = config_player_str(config, player->name,
                                             "progress_bar_head", ">");
        char *bar = have_progress
            ? format_progress_bar(fraction, width, filled, empty, head)
            : xstrdup("");
        repl_set(&replacements, "bar", bar, 4);
        repl_set(&replacements, "progress", bar, 4);
        free(bar);
    } else {
        repl_set(&replacements, "bar", "", 1);
        repl_set(&replacements, "progress", "", 1);
    }
    repl_set_fmt(&replacements, "percent", 1, "%d", progress_percent(fraction));

    const char *details_fmt = config_opt_str(config, "details", "{title}\nby {artist}");
    char *details = format_template(&replacements, details_fmt, DRP_FIELD_MAX);

    const char *state_fmt = config_opt_str(config, "state_stopped", "{state}");
    if (have_progress && player->status == PLAYBACK_PLAYING)
        state_fmt = config_opt_str(config, "state_playing", "{state} [{bar}] {percent}%");
    else if (have_progress && player->status == PLAYBACK_PAUSED)
        state_fmt = config_opt_str(config, "state_paused", "{state} [{bar}] {percent}%");
    char *state = format_template(&replacements, state_fmt, DRP_FIELD_MAX);

    /* Discord shows this caption on the line below the state/progress bar. */
    const char *large_text_fmt = config_player_str(config, player->name,
                                                  "large_image_text",
                                                  "{artist} | {player}");
    char *large_text = format_template(&replacements, large_text_fmt, DRP_FIELD_MAX);

    const char *name_fmt = config_opt_str(config, "activity_name", "{title} (mpris2)");
    char *name = format_template(&replacements, name_fmt, DRP_FIELD_MAX);

    cJSON *activity = cJSON_CreateObject();
    /* Discord activity type 2 = Listening, so the details field is shown as
       the track being listened to instead of a game being played. */
    cJSON_AddNumberToObject(activity, "type", 2);
    cJSON_AddStringToObject(activity, "name", name);
    cJSON_AddStringToObject(activity, "details", details);
    cJSON_AddStringToObject(activity, "state", state);
    free(details);
    free(state);
    free(name);

    cJSON *timestamps = cJSON_AddObjectToObject(activity, "timestamps");
    if (have_progress && player->status == PLAYBACK_PLAYING) {
        const char *show_time = config_player_str(config, player->name, "show_time", "elapsed");
        double now = (double)now_millis() / 1000.0;
        double start = now - (double)position_us / 1e6;
        if (strcmp(show_time, "elapsed") == 0) {
            cJSON_AddNumberToObject(timestamps, "start", (double)(int64_t)start);
        } else if (strcmp(show_time, "remaining") == 0) {
            cJSON_AddNumberToObject(timestamps, "end",
                                    (double)(int64_t)(start +
                                    (double)metadata->length_us / 1e6));
        }
    }

    add_assets(activity, player->name, player, metadata, config, large_text);
    free(large_text);
    repl_free(&replacements);
    return activity;
}

bool app_tick(App *app)
{
    size_t count = 0;
    Player *players = mpris_list_players(app->mpris, &count);
    const Player *player = select_player(app, players, count);

    if (!player) {
        if (app->active_bus_name) {
            log_message(DRP_LOG_INFO, "app", "Player '%s' unselected", app->active_bus_name);
            free(app->active_bus_name);
            app->active_bus_name = NULL;
        }
        if (app->last_activity) {
            char *error = NULL;
            if (!discord_clear_activity(app->discord, &error)) {
                mpris_players_free(players, count);
                return false;
            }
            free(error);
            free(app->last_activity);
            app->last_activity = NULL;
        }
        mpris_players_free(players, count);
        return true;
    }

    if (!app->active_bus_name || strcmp(app->active_bus_name, player->bus_name) != 0) {
        log_message(DRP_LOG_INFO, "app", "Selected player bus '%s'", player->bus_name);
        free(app->active_bus_name);
        app->active_bus_name = xstrdup(player->bus_name);
    }

    Metadata metadata;
    int64_t position_us = 0;
    bool has_position = false;
    if (mpris_get_metadata(app->mpris, player, &metadata,
                           &position_us, &has_position) != 0) {
        log_message(DRP_LOG_WARNING, "app", "Could not read properties of %s", player->name);
        mpris_players_free(players, count);
        return true;
    }

    cJSON *activity = build_activity(app, player, &metadata, position_us, has_position);
    metadata_free(&metadata);

    char *serialized = cJSON_PrintUnformatted(activity);
    if (!app->last_activity || strcmp(serialized, app->last_activity) != 0) {
        char *error = NULL;
        if (!discord_set_activity(app->discord, activity, &error)) {
            free(serialized);
            cJSON_Delete(activity);
            mpris_players_free(players, count);
            return false;
        }
        if (error) {
            log_message(DRP_LOG_ERROR, "app", "Error setting activity: %s", error);
            free(error);
        }
        free(app->last_activity);
        app->last_activity = serialized;
    } else {
        log_message(DRP_LOG_DEBUG, "app", "Activity unchanged, not sending");
        free(serialized);
    }
    cJSON_Delete(activity);
    mpris_players_free(players, count);
    return true;
}

static bool connect_discord(App *app)
{
    double wait = (double)config_global_int(app->config, "reconnect_wait", 1);
    if (wait <= 0)
        wait = 1;
    while (!app_stop_requested() && !discord_connect(app->discord)) {
        log_message(DRP_LOG_DEBUG, "app", "Trying to connect to Discord client...");
        app_sleep(wait);
    }
    return discord_is_connected(app->discord);
}

int app_run(App *app)
{
    double poll_interval;
    double reconnect_wait;

    if (!connect_discord(app))
        return 0;

    while (!app_stop_requested()) {
        config_maybe_reload(app->config);
        poll_interval = (double)config_global_int(app->config, "poll_interval", 10);
        if (poll_interval <= 0)
            poll_interval = 10;
        reconnect_wait = (double)config_global_int(app->config, "reconnect_wait", 1);
        if (reconnect_wait <= 0)
            reconnect_wait = 1;

        bool ok = app_tick(app);
        if (!ok) {
            log_message(DRP_LOG_INFO, "app", "Connection to Discord client lost. Reconnecting...");
            discord_disconnect(app->discord);
            free(app->last_activity);
            app->last_activity = NULL;
            app_sleep(reconnect_wait);
            if (!connect_discord(app))
                break;
        }
        app_sleep(poll_interval);
    }

    if (app->last_activity) {
        discord_clear_activity(app->discord, NULL);
        free(app->last_activity);
        app->last_activity = NULL;
    }
    discord_disconnect(app->discord);
    return 0;
}
