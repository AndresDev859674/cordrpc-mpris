#ifndef DRP_DISCORD_H
#define DRP_DISCORD_H

#include <stdbool.h>

#include <cjson/cJSON.h>

typedef struct {
    int fd;
    bool connected;
    char *client_id;
} Discord;

void discord_init(Discord *discord, const char *client_id);
void discord_free(Discord *discord);

bool discord_is_connected(const Discord *discord);
bool discord_connect(Discord *discord);
void discord_disconnect(Discord *discord);

/* Returns true when Discord acknowledged the request. If the reply carried an
 * ERROR event, its message is returned in *error (caller must free it). */
bool discord_set_activity(Discord *discord, cJSON *activity, char **error);
bool discord_clear_activity(Discord *discord, char **error);

#endif /* DRP_DISCORD_H */
