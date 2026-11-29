#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/config.h"
#include "../src/format.h"
#include "../src/util.h"

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(condition)) {                                                    \
            failures++;                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                                      \
    } while (0)

static void test_config(void)
{
    Config config;
    config_init(&config, "/dev/null"); /* deterministic: no user config */

    CHECK(config_global_int(&config, "poll_interval", 0) == 10);
    CHECK(config_global_str(&config, "log_level", NULL) &&
          strcmp(config_global_str(&config, "log_level", ""), "WARNING") == 0);
    CHECK(config_opt_bool(&config, "show_paused", false));
    CHECK(!config_opt_bool(&config, "show_stopped", true));
    CHECK(strcmp(config_opt_str(&config, "activity_name", ""),
                 "{title} (mpris2)") == 0);
    CHECK(strcmp(config_opt_str(&config, "details", ""), "{title}") == 0);
    CHECK(strcmp(config_opt_str(&config, "state_playing", ""),
                 "{state} {bar} {percent}%") == 0);
    CHECK(strcmp(config_opt_str(&config, "state_paused", ""),
                 "{state} {bar} {percent}%") == 0);
    CHECK(config_opt_int(&config, "progress_bar_width", 0) == 10);
    CHECK(config_opt_bool(&config, "upload_images", false));
    CHECK(strstr(config_opt_str(&config, "large_image", ""), "text=MPRIS") != NULL);
    CHECK(strcmp(config_opt_str(&config, "large_image_text", ""),
                 "{artist} | {player}") == 0);
    CHECK(strcmp(config_opt_str(&config, "large_image_mode", ""), "fallback") == 0);
    CHECK(config_player_bool(&config, "Spotify", "ignore", false));
    CHECK(!config_player_bool(&config, "mpv", "ignore", true));
    CHECK(strcmp(config_opt_str(&config, "image_host", ""),
                 "https://uguu.se/upload.php") == 0);

    TomlDoc override;
    toml_doc_init(&override);
    const char *text =
        "[global]\n"
        "poll_interval = 25\n"
        "[options]\n"
        "details = \"{artist} - {title}\"\n"
        "progress_bar = false\n"
        "[player.mpv]\n"
        "ignore = true\n";
    CHECK(toml_parse_string(&override, text) == 0);
    toml_doc_overlay(&config.doc, &override);
    CHECK(config_global_int(&config, "poll_interval", 0) == 25);
    CHECK(strcmp(config_opt_str(&config, "details", ""), "{artist} - {title}") == 0);
    CHECK(!config_opt_bool(&config, "progress_bar", true));
    CHECK(config_player_bool(&config, "mpv", "ignore", false));
    toml_doc_free(&override);
    config_free(&config);
}

static void test_toml_escapes(void)
{
    TomlDoc doc;
    toml_doc_init(&doc);
    CHECK(toml_parse_string(&doc,
                            "[options]\n"
                            "details = \"{title}\\nby {artist}\"\n"
                            "quoted = \"a \\\"quote\\\"\"\n"
                            "number = -5\n"
                            "flag = false # trailing comment\n") == 0);
    CHECK(strcmp(toml_get_str(&doc, "options", "details", ""), "{title}\nby {artist}") == 0);
    CHECK(strcmp(toml_get_str(&doc, "options", "quoted", ""), "a \"quote\"") == 0);
    CHECK(toml_get_int(&doc, "options", "number", 0) == -5);
    CHECK(!toml_get_bool(&doc, "options", "flag", true));
    toml_doc_free(&doc);
}

static void test_formatting(void)
{
    char *timestamp = format_timestamp(0);
    CHECK(strcmp(timestamp, "0:00") == 0);
    free(timestamp);
    timestamp = format_timestamp(65000000);
    CHECK(strcmp(timestamp, "1:05") == 0);
    free(timestamp);
    timestamp = format_timestamp(3661000000LL);
    CHECK(strcmp(timestamp, "1:01:01") == 0);
    free(timestamp);

    char *bar = format_progress_bar(0.0, 10, "=", "-", ">");
    CHECK(strcmp(bar, "----------") == 0);
    free(bar);
    bar = format_progress_bar(0.5, 10, "=", "-", ">");
    CHECK(strcmp(bar, "=====>----") == 0);
    free(bar);
    bar = format_progress_bar(1.0, 10, "=", "-", ">");
    CHECK(strcmp(bar, "==========") == 0);
    free(bar);
    CHECK(progress_percent(0.5) == 50);
    CHECK(progress_percent(2.0) == 100);

    Replacements replacements;
    repl_init(&replacements);
    repl_set(&replacements, "title", "A Very Long Song Title That Goes On And On", 4);
    repl_set(&replacements, "artist", "Some Artist", 2);

    char *text = format_template(&replacements, "{title} by {artist}", 100);
    CHECK(strcmp(text, "A Very Long Song Title That Goes On And On by Some Artist") == 0);
    free(text);

    text = format_template(&replacements, "{title} by {artist}", 20);
    CHECK(utf8_len(text) <= 20);
    CHECK(strstr(text, "…") != NULL);
    free(text);

    repl_set(&replacements, "title", "日本語のタイトルです", 4);
    text = format_template(&replacements, "{title}", 4);
    CHECK(utf8_len(text) <= 4);
    free(text);

    repl_free(&replacements);
}

int main(void)
{
    test_config();
    test_toml_escapes();
    test_formatting();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
