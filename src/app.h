#ifndef DRP_APP_H
#define DRP_APP_H

#include <stdbool.h>

#include "config.h"
#include "discord.h"
#include "mpris.h"

#define DRP_CLIENT_ID "435587535150907392"
#define DRP_FIELD_MAX 128

typedef struct {
    Config *config;
    Mpris *mpris;
    Discord *discord;
    char *active_bus_name;
    char *last_activity; /* serialized JSON of the last presence we sent */
} App;

void app_init(App *app, Config *config, Mpris *mpris, Discord *discord);
void app_free(App *app);

/* Runs until app_request_stop() is called. */
int app_run(App *app);

/* Performs one poll/update. Returns false when the Discord link was lost. */
bool app_tick(App *app);

void app_request_stop(void);
bool app_stop_requested(void);

#endif /* DRP_APP_H */
