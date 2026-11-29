#ifndef DRP_MPRIS_H
#define DRP_MPRIS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dbus/dbus.h>

typedef enum {
    PLAYBACK_PLAYING = 0,
    PLAYBACK_PAUSED,
    PLAYBACK_STOPPED,
    PLAYBACK_UNKNOWN,
} PlaybackStatus;

typedef struct {
    char *bus_name;
    char *name; /* Identity */
    PlaybackStatus status;
} Player;

typedef struct {
    char **keys;   /* metadata keys with ':' replaced by '_' */
    char **values;
    size_t count;
    size_t capacity;

    int64_t length_us;
    char *art_url;
    char *title;
    char *artist;
    char *album_artist;
    char *album;
} Metadata;

typedef struct {
    DBusConnection *connection;
} Mpris;

const char *playback_status_name(PlaybackStatus status);
const char *playback_status_lower(PlaybackStatus status);
PlaybackStatus playback_status_from_string(const char *value);

int mpris_init(Mpris *mpris);
void mpris_free(Mpris *mpris);

/* Returns a newly allocated array of players; free with mpris_players_free(). */
Player *mpris_list_players(Mpris *mpris, size_t *count);
void mpris_players_free(Player *players, size_t count);

/* Fetches all Player properties for one player. Returns 0 on success. */
int mpris_get_metadata(Mpris *mpris, const Player *player, Metadata *metadata,
                       int64_t *position_us, bool *has_position);
void metadata_free(Metadata *metadata);
const char *metadata_get(const Metadata *metadata, const char *key);

#endif /* DRP_MPRIS_H */
