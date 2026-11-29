#include <curl/curl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "config.h"
#include "discord.h"
#include "image.h"
#include "log.h"
#include "mpris.h"
#include "util.h"
#include "version.h"

static void usage(const char *program)
{
    printf("Usage: %s [options]\n\n"
           "Discord Rich Presence for MPRIS media players.\n\n"
           "Options:\n"
           "  -c, --config PATH   Use a specific configuration file\n"
           "  -d, --debug         Enable debug logging\n"
           "  -q, --quiet         Only log errors\n"
           "  -v, --verbose       Enable info logging\n"
           "  -h, --help          Show this help and exit\n"
           "  -V, --version       Show the version and exit\n",
           program);
}

static void handle_signal(int signal_number)
{
    (void)signal_number;
    app_request_stop();
}

int main(int argc, char **argv)
{
    const char *config_path = NULL;
    LogLevel cli_level = DRP_LOG_WARNING;
    bool cli_level_set = false;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(argv[0]);
            return 0;
        }
        if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("discordrp-mpris %s\n", DRP_VERSION);
            return 0;
        }
        if (strcmp(arg, "-d") == 0 || strcmp(arg, "--debug") == 0) {
            cli_level = DRP_LOG_DEBUG;
            cli_level_set = true;
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
            cli_level = DRP_LOG_INFO;
            cli_level_set = true;
        } else if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
            cli_level = DRP_LOG_ERROR;
            cli_level_set = true;
        } else if (strcmp(arg, "-c") == 0 || strcmp(arg, "--config") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: option %s requires a path\n", argv[0], arg);
                return 2;
            }
            config_path = argv[++i];
        } else if (str_starts_with(arg, "--config=")) {
            config_path = arg + strlen("--config=");
        } else {
            fprintf(stderr, "%s: unknown option '%s' (try --help)\n", argv[0], arg);
            return 2;
        }
    }

    Config config;
    config_init(&config, config_path);

    if (cli_level_set) {
        log_set_level(cli_level);
    } else if (config_global_bool(&config, "debug", false)) {
        log_set_level(DRP_LOG_DEBUG);
    } else {
        log_set_level(log_level_from_name(
            config_global_str(&config, "log_level", "WARNING"), DRP_LOG_WARNING));
    }
    config_validate(&config);

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != 0) {
        log_message(DRP_LOG_ERROR, "main", "Could not initialize libcurl");
        config_free(&config);
        return 1;
    }

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGHUP, &action, NULL);

    /* A closed Discord pipe must not terminate the daemon. */
    struct sigaction ignore = action;
    ignore.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &ignore, NULL);

    Mpris mpris;
    if (mpris_init(&mpris) != 0) {
        log_message(DRP_LOG_ERROR, "main", "No session bus available; nothing to do");
        curl_global_cleanup();
        config_free(&config);
        return 1;
    }

    Discord discord;
    discord_init(&discord, DRP_CLIENT_ID);

    App app;
    app_init(&app, &config, &mpris, &discord);
    log_message(DRP_LOG_DEBUG, "main", "Starting discordrp-mpris %s", DRP_VERSION);
    int result = app_run(&app);

    app_free(&app);
    discord_free(&discord);
    mpris_free(&mpris);
    image_cache_clear();
    curl_global_cleanup();
    config_free(&config);
    return result;
}
