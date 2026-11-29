#include "mpris.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "util.h"

#define MPRIS_BUS_BASE "org.mpris.MediaPlayer2"
#define MPRIS_PATH "/org/mpris/MediaPlayer2"
#define MPRIS_IFACE MPRIS_BUS_BASE
#define PLAYER_IFACE MPRIS_BUS_BASE ".Player"
#define PROPS_IFACE "org.freedesktop.DBus.Properties"
#define DBUS_IFACE "org.freedesktop.DBus"
#define DBUS_PATH "/org/freedesktop/DBus"
#define DBUS_TIMEOUT_MS 3000

const char *playback_status_name(PlaybackStatus status)
{
    switch (status) {
    case PLAYBACK_PLAYING: return "Playing";
    case PLAYBACK_PAUSED:  return "Paused";
    case PLAYBACK_STOPPED: return "Stopped";
    case PLAYBACK_UNKNOWN: return "Unknown";
    }
    return "Unknown";
}

const char *playback_status_lower(PlaybackStatus status)
{
    switch (status) {
    case PLAYBACK_PLAYING: return "playing";
    case PLAYBACK_PAUSED:  return "paused";
    case PLAYBACK_STOPPED: return "stopped";
    case PLAYBACK_UNKNOWN: return "unknown";
    }
    return "unknown";
}

PlaybackStatus playback_status_from_string(const char *value)
{
    if (!value)
        return PLAYBACK_UNKNOWN;
    if (strcmp(value, "Playing") == 0)
        return PLAYBACK_PLAYING;
    if (strcmp(value, "Paused") == 0)
        return PLAYBACK_PAUSED;
    if (strcmp(value, "Stopped") == 0)
        return PLAYBACK_STOPPED;
    return PLAYBACK_UNKNOWN;
}

static DBusMessage *call_method(DBusConnection *conn, const char *destination,
                                const char *path, const char *iface, const char *method,
                                int first_arg_type, ...)
{
    DBusMessage *message = dbus_message_new_method_call(destination, path, iface, method);
    if (!message)
        return NULL;

    if (first_arg_type != DBUS_TYPE_INVALID) {
        va_list args;
        va_start(args, first_arg_type);
        dbus_message_append_args_valist(message, first_arg_type, args);
        va_end(args);
    }

    DBusError error;
    dbus_error_init(&error);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(
        conn, message, DBUS_TIMEOUT_MS, &error);
    dbus_message_unref(message);
    if (!reply) {
        log_message(DRP_LOG_DEBUG, "mpris", "%s on %s failed: %s", method, destination,
                    error.message ? error.message : "unknown error");
        dbus_error_free(&error);
        return NULL;
    }
    dbus_error_free(&error);
    return reply;
}

static DBusMessage *get_property(DBusConnection *conn, const char *destination,
                                 const char *iface, const char *property)
{
    char *iface_arg = (char *)iface;
    char *prop_arg = (char *)property;
    return call_method(conn, destination, MPRIS_PATH, PROPS_IFACE, "Get",
                       DBUS_TYPE_STRING, &iface_arg,
                       DBUS_TYPE_STRING, &prop_arg,
                       DBUS_TYPE_INVALID);
}

static DBusMessage *get_all_properties(DBusConnection *conn, const char *destination,
                                       const char *iface)
{
    char *iface_arg = (char *)iface;
    return call_method(conn, destination, MPRIS_PATH, PROPS_IFACE, "GetAll",
                       DBUS_TYPE_STRING, &iface_arg, DBUS_TYPE_INVALID);
}

typedef struct {
    char *str;
    char **list;
    size_t list_len;
    int64_t number;
    bool is_number;
} DbusValue;

static void dbus_value_init(DbusValue *value)
{
    memset(value, 0, sizeof(*value));
}

static void dbus_value_free(DbusValue *value)
{
    free(value->str);
    for (size_t i = 0; i < value->list_len; i++)
        free(value->list[i]);
    free(value->list);
    dbus_value_init(value);
}

static void dbus_value_set_number(DbusValue *value, double number, bool integral)
{
    char buf[64];
    if (integral) {
        value->number = (int64_t)number;
        snprintf(buf, sizeof(buf), "%lld", (long long)value->number);
    } else {
        value->number = (int64_t)number;
        snprintf(buf, sizeof(buf), "%g", number);
    }
    value->is_number = true;
    free(value->str);
    value->str = xstrdup(buf);
}

static int dbus_value_from_variant(DBusMessageIter *variant, DbusValue *value)
{
    DBusMessageIter inner;
    if (dbus_message_iter_get_arg_type(variant) != DBUS_TYPE_VARIANT)
        return -1;
    dbus_message_iter_recurse(variant, &inner);

    switch (dbus_message_iter_get_arg_type(&inner)) {
    case DBUS_TYPE_STRING: {
        const char *str = NULL;
        dbus_message_iter_get_basic(&inner, &str);
        value->str = xstrdup(str ? str : "");
        break;
    }
    case DBUS_TYPE_INT64: {
        dbus_int64_t number = 0;
        dbus_message_iter_get_basic(&inner, &number);
        dbus_value_set_number(value, (double)number, true);
        break;
    }
    case DBUS_TYPE_UINT64: {
        dbus_uint64_t number = 0;
        dbus_message_iter_get_basic(&inner, &number);
        value->number = (int64_t)number;
        dbus_value_set_number(value, (double)number, true);
        break;
    }
    case DBUS_TYPE_INT32: {
        dbus_int32_t number = 0;
        dbus_message_iter_get_basic(&inner, &number);
        dbus_value_set_number(value, number, true);
        break;
    }
    case DBUS_TYPE_UINT32: {
        dbus_uint32_t number = 0;
        dbus_message_iter_get_basic(&inner, &number);
        dbus_value_set_number(value, number, true);
        break;
    }
    case DBUS_TYPE_DOUBLE: {
        double number = 0;
        dbus_message_iter_get_basic(&inner, &number);
        dbus_value_set_number(value, number, false);
        break;
    }
    case DBUS_TYPE_BOOLEAN: {
        dbus_bool_t flag = FALSE;
        dbus_message_iter_get_basic(&inner, &flag);
        value->str = xstrdup(flag ? "true" : "false");
        break;
    }
    case DBUS_TYPE_ARRAY: {
        DBusMessageIter array;
        dbus_message_iter_recurse(&inner, &array);
        if (dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_STRING) {
            size_t capacity = 4;
            value->list = xcalloc(capacity, sizeof(*value->list));
            while (dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_STRING) {
                const char *str = NULL;
                dbus_message_iter_get_basic(&array, &str);
                if (value->list_len == capacity) {
                    capacity *= 2;
                    value->list = xrealloc(value->list, capacity * sizeof(*value->list));
                }
                value->list[value->list_len++] = xstrdup(str ? str : "");
                dbus_message_iter_next(&array);
            }
            size_t total = 1;
            for (size_t i = 0; i < value->list_len; i++)
                total += strlen(value->list[i]) + (i ? 3 : 0);
            value->str = xcalloc(1, total);
            for (size_t i = 0; i < value->list_len; i++) {
                if (i)
                    strcat(value->str, " & ");
                strcat(value->str, value->list[i]);
            }
        } else {
            value->str = xstrdup("");
        }
        break;
    }
    default:
        value->str = xstrdup("");
        break;
    }
    return 0;
}

static int read_property_string(DBusConnection *conn, const char *destination,
                                const char *iface, const char *property, char **out)
{
    *out = NULL;
    DBusMessage *reply = get_property(conn, destination, iface, property);
    if (!reply)
        return -1;
    DBusMessageIter iter;
    DbusValue value;
    dbus_value_init(&value);
    if (dbus_message_iter_init(reply, &iter) &&
        dbus_value_from_variant(&iter, &value) == 0 && value.str) {
        *out = xstrdup(value.str);
    }
    dbus_value_free(&value);
    dbus_message_unref(reply);
    return *out ? 0 : -1;
}

int mpris_init(Mpris *mpris)
{
    memset(mpris, 0, sizeof(*mpris));
    DBusError error;
    dbus_error_init(&error);
    mpris->connection = dbus_bus_get(DBUS_BUS_SESSION, &error);
    if (!mpris->connection) {
        log_message(DRP_LOG_ERROR, "mpris", "Cannot connect to session bus: %s",
                    error.message ? error.message : "unknown error");
        dbus_error_free(&error);
        return -1;
    }
    dbus_error_free(&error);
    /* libdbus keeps a shared connection; no explicit teardown is needed. */
    return 0;
}

void mpris_free(Mpris *mpris)
{
    mpris->connection = NULL;
}

Player *mpris_list_players(Mpris *mpris, size_t *count)
{
    *count = 0;
    if (!mpris->connection)
        return NULL;

    DBusMessage *reply = call_method(mpris->connection, DBUS_IFACE, DBUS_PATH, DBUS_IFACE,
                                     "ListNames", DBUS_TYPE_INVALID);
    if (!reply)
        return NULL;

    size_t capacity = 8;
    Player *players = xcalloc(capacity, sizeof(*players));
    DBusMessageIter iter, array;
    if (dbus_message_iter_init(reply, &iter) &&
        dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&iter, &array);
        while (dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_STRING) {
            const char *bus_name = NULL;
            dbus_message_iter_get_basic(&array, &bus_name);
            dbus_message_iter_next(&array);
            if (!bus_name || !str_starts_with(bus_name, MPRIS_BUS_BASE "."))
                continue;

            char *identity = NULL;
            if (read_property_string(mpris->connection, bus_name, MPRIS_IFACE,
                                     "Identity", &identity) != 0) {
                log_message(DRP_LOG_DEBUG, "mpris",
                            "Player %s does not advertise Identity", bus_name);
                continue;
            }
            char *status_text = NULL;
            PlaybackStatus status = PLAYBACK_UNKNOWN;
            if (read_property_string(mpris->connection, bus_name, PLAYER_IFACE,
                                     "PlaybackStatus", &status_text) == 0)
                status = playback_status_from_string(status_text);
            free(status_text);

            if (*count == capacity) {
                capacity *= 2;
                players = xrealloc(players, capacity * sizeof(*players));
            }
            players[*count].bus_name = xstrdup(bus_name);
            players[*count].name = identity;
            players[*count].status = status;
            (*count)++;
        }
    }
    dbus_message_unref(reply);
    return players;
}

void mpris_players_free(Player *players, size_t count)
{
    if (!players)
        return;
    for (size_t i = 0; i < count; i++) {
        free(players[i].bus_name);
        free(players[i].name);
    }
    free(players);
}

static void metadata_add(Metadata *metadata, const char *key, const char *value)
{
    if (!key || !value)
        return;
    if (metadata->count == metadata->capacity) {
        metadata->capacity = metadata->capacity ? metadata->capacity * 2 : 16;
        metadata->keys = xrealloc(metadata->keys, metadata->capacity * sizeof(char *));
        metadata->values = xrealloc(metadata->values, metadata->capacity * sizeof(char *));
    }
    metadata->keys[metadata->count] = str_replace_char(key, ':', '_');
    metadata->values[metadata->count] = xstrdup(value);
    metadata->count++;
}

const char *metadata_get(const Metadata *metadata, const char *key)
{
    if (!metadata)
        return NULL;
    for (size_t i = 0; i < metadata->count; i++) {
        if (strcmp(metadata->keys[i], key) == 0)
            return metadata->values[i];
    }
    return NULL;
}

void metadata_free(Metadata *metadata)
{
    for (size_t i = 0; i < metadata->count; i++) {
        free(metadata->keys[i]);
        free(metadata->values[i]);
    }
    free(metadata->keys);
    free(metadata->values);
    free(metadata->art_url);
    free(metadata->title);
    free(metadata->artist);
    free(metadata->album_artist);
    free(metadata->album);
    memset(metadata, 0, sizeof(*metadata));
}

/* Flattens the nested a{sv} Metadata property into the replacements map. */
static void parse_metadata_variant(DBusMessageIter *variant, Metadata *metadata)
{
    DBusMessageIter inner, array;
    if (dbus_message_iter_get_arg_type(variant) != DBUS_TYPE_VARIANT)
        return;
    dbus_message_iter_recurse(variant, &inner);
    if (dbus_message_iter_get_arg_type(&inner) != DBUS_TYPE_ARRAY)
        return;
    dbus_message_iter_recurse(&inner, &array);

    while (dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter entry;
        dbus_message_iter_recurse(&array, &entry);
        if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_STRING)
            break;
        const char *key = NULL;
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);

        DbusValue value;
        dbus_value_init(&value);
        if (key && dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_VARIANT &&
            dbus_value_from_variant(&entry, &value) == 0 && value.str)
            metadata_add(metadata, key, value.str);
        dbus_value_free(&value);
        dbus_message_iter_next(&array);
    }
}

static void parse_prop_dict(DBusMessage *reply, Metadata *metadata)
{
    DBusMessageIter iter, array;
    if (!dbus_message_iter_init(reply, &iter) ||
        dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_ARRAY)
        return;
    dbus_message_iter_recurse(&iter, &array);

    while (dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter entry;
        dbus_message_iter_recurse(&array, &entry);
        if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_STRING)
            break;
        const char *key = NULL;
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);

        if (key && strcmp(key, "Metadata") == 0) {
            parse_metadata_variant(&entry, metadata);
        } else {
            DbusValue value;
            dbus_value_init(&value);
            if (key && dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_VARIANT &&
                dbus_value_from_variant(&entry, &value) == 0 && value.str)
                metadata_add(metadata, key, value.str);
            dbus_value_free(&value);
        }
        dbus_message_iter_next(&array);
    }
}

int mpris_get_metadata(Mpris *mpris, const Player *player, Metadata *metadata,
                       int64_t *position_us, bool *has_position)
{
    memset(metadata, 0, sizeof(*metadata));
    *position_us = 0;
    *has_position = false;
    if (!mpris->connection)
        return -1;

    DBusMessage *reply = get_all_properties(mpris->connection, player->bus_name, PLAYER_IFACE);
    if (!reply)
        return -1;
    parse_prop_dict(reply, metadata);
    dbus_message_unref(reply);

    metadata->title = xstrdup(metadata_get(metadata, "xesam_title") ?
                              metadata_get(metadata, "xesam_title") : "N/A");
    metadata->artist = xstrdup(metadata_get(metadata, "xesam_artist") ?
                               metadata_get(metadata, "xesam_artist") : "N/A");
    metadata->album_artist = xstrdup(metadata_get(metadata, "xesam_albumArtist") ?
                                     metadata_get(metadata, "xesam_albumArtist") : "N/A");
    metadata->album = xstrdup(metadata_get(metadata, "xesam_album") ?
                              metadata_get(metadata, "xesam_album") : "N/A");
    const char *art = metadata_get(metadata, "mpris_artUrl");
    if (art)
        metadata->art_url = xstrdup(art);
    const char *length = metadata_get(metadata, "mpris_length");
    if (length)
        metadata->length_us = strtoll(length, NULL, 10);

    /* Position is not available on every player (e.g. Firefox). */
    DBusMessage *pos_reply = get_property(mpris->connection, player->bus_name,
                                          PLAYER_IFACE, "Position");
    if (pos_reply) {
        DBusMessageIter iter;
        DbusValue value;
        dbus_value_init(&value);
        if (dbus_message_iter_init(pos_reply, &iter) &&
            dbus_value_from_variant(&iter, &value) == 0 && value.is_number) {
            *position_us = value.number;
            *has_position = true;
        } else {
            log_message(DRP_LOG_DEBUG, "mpris", "Failed to parse Position for %s",
                        player->name);
        }
        dbus_value_free(&value);
        dbus_message_unref(pos_reply);
    } else {
        log_message(DRP_LOG_DEBUG, "mpris", "Position unavailable for %s", player->name);
    }

    return 0;
}
