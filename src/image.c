#include "image.h"

#include <curl/curl.h>
#include <cjson/cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "util.h"

#define CACHE_SIZE 3

typedef struct {
    char *data;
    size_t size;
} Memory;

typedef struct {
    char *key;
    char *url;
} CacheEntry;

static CacheEntry cache[CACHE_SIZE];
static size_t cache_next = 0;

void image_cache_clear(void)
{
    for (size_t i = 0; i < CACHE_SIZE; i++) {
        free(cache[i].key);
        free(cache[i].url);
        cache[i].key = cache[i].url = NULL;
    }
    cache_next = 0;
}

static size_t write_callback(char *contents, size_t size, size_t nmemb, void *userdata)
{
    size_t total = size * nmemb;
    Memory *memory = userdata;
    char *grown = xrealloc(memory->data, memory->size + total + 1);
    memory->data = grown;
    memcpy(grown + memory->size, contents, total);
    memory->size += total;
    grown[memory->size] = '\0';
    return total;
}

static CURL *new_easy_handle(Memory *memory)
{
    CURL *curl = curl_easy_init();
    if (!curl)
        return NULL;
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "discordrp-mpris");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, memory);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    return curl;
}

static bool fetch_into_memory(const char *url, Memory *memory)
{
    memset(memory, 0, sizeof(*memory));
    CURL *curl = new_easy_handle(memory);
    if (!curl)
        return false;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    CURLcode result = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK) {
        log_message(DRP_LOG_DEBUG, "image", "Failed to fetch %s: %s",
                    url, curl_easy_strerror(result));
        /* libcurl may be built without the file protocol. */
        if (str_starts_with(url, "file://")) {
            char *path = xstrdup(url + 7);
            char *contents = read_file(path, &memory->size);
            free(path);
            if (contents) {
                free(memory->data);
                memory->data = contents;
                return true;
            }
            memory->size = 0;
        }
        return false;
    }
    return true;
}

static char *cached_url(const char *art_url)
{
    for (size_t i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].key && strcmp(cache[i].key, art_url) == 0)
            return xstrdup(cache[i].url);
    }
    return NULL;
}

static void cache_put(const char *art_url, const char *url)
{
    size_t slot = cache_next++ % CACHE_SIZE;
    free(cache[slot].key);
    free(cache[slot].url);
    cache[slot].key = xstrdup(art_url);
    cache[slot].url = xstrdup(url);
}

static bool is_http_url(const char *text)
{
    return text && (str_starts_with(text, "http://") ||
                    str_starts_with(text, "https://"));
}

/* Different hosts return either a bare URL or JSON (uguu.se, pomf, ...). */
static char *extract_upload_url(const char *response)
{
    if (!response)
        return NULL;

    char *text = str_trim(response);
    if (is_http_url(text))
        return text;

    char *url = NULL;
    cJSON *json = cJSON_Parse(text);
    if (json) {
        const cJSON *value = cJSON_GetObjectItemCaseSensitive(json, "url");
        if (!value) {
            const cJSON *files = cJSON_GetObjectItemCaseSensitive(json, "files");
            if (cJSON_IsArray(files))
                value = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(files, 0), "url");
        }
        if (!value) {
            const cJSON *data = cJSON_GetObjectItemCaseSensitive(json, "data");
            if (data)
                value = cJSON_GetObjectItemCaseSensitive(data, "url");
        }
        if (value && cJSON_IsString(value) && is_http_url(value->valuestring))
            url = xstrdup(value->valuestring);
        cJSON_Delete(json);
    }
    free(text);
    return url;
}

char *image_upload(const Config *config, const char *art_url)
{
    if (!art_url || !*art_url)
        return NULL;

    char *cached = cached_url(art_url);
    if (cached) {
        log_message(DRP_LOG_DEBUG, "image", "Using cached upload for %s", art_url);
        return cached;
    }

    const char *host = config_opt_str(config, "image_host", NULL);
    if (!host || !*host) {
        log_message(DRP_LOG_ERROR, "image", "No image_host configured");
        return NULL;
    }

    Memory art = { 0 };
    if (!fetch_into_memory(art_url, &art) || art.size == 0) {
        log_message(DRP_LOG_ERROR, "image", "Could not download album art from %s", art_url);
        free(art.data);
        return NULL;
    }

    Memory response = { 0 };
    CURL *curl = new_easy_handle(&response);
    if (!curl) {
        free(art.data);
        return NULL;
    }
    curl_mime *mime = curl_mime_init(curl);
    curl_mimepart *part = curl_mime_addpart(mime);
    curl_mime_name(part, "files[]");
    curl_mime_filename(part, "cover.jpg");
    curl_mime_data(part, art.data, art.size);
    curl_easy_setopt(curl, CURLOPT_URL, host);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);

    CURLcode result = curl_easy_perform(curl);
    curl_mime_free(mime);
    curl_easy_cleanup(curl);
    free(art.data);

    if (result != CURLE_OK) {
        log_message(DRP_LOG_ERROR, "image", "Could not upload album art: %s",
                    curl_easy_strerror(result));
        free(response.data);
        return NULL;
    }

    char *url = extract_upload_url(response.data ? response.data : "");
    free(response.data);
    if (!url) {
        log_message(DRP_LOG_ERROR, "image",
                    "Image host did not return a usable URL (check image_host)");
        return NULL;
    }

    log_message(DRP_LOG_INFO, "image", "Uploaded album art: %s", url);
    cache_put(art_url, url);
    return url;
}
