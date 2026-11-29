#include "discord.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "log.h"
#include "util.h"

#define OP_HANDSHAKE 0
#define OP_FRAME 1
#define OP_CLOSE 2
#define MAX_PAYLOAD (1024 * 1024)
#define IO_TIMEOUT_SEC 3

void discord_init(Discord *discord, const char *client_id)
{
    memset(discord, 0, sizeof(*discord));
    discord->fd = -1;
    discord->client_id = xstrdup(client_id);
}

void discord_free(Discord *discord)
{
    discord_disconnect(discord);
    free(discord->client_id);
    memset(discord, 0, sizeof(*discord));
    discord->fd = -1;
}

bool discord_is_connected(const Discord *discord)
{
    return discord->connected && discord->fd >= 0;
}

static void put_u32_le(unsigned char *buf, uint32_t value)
{
    buf[0] = (unsigned char)(value & 0xff);
    buf[1] = (unsigned char)((value >> 8) & 0xff);
    buf[2] = (unsigned char)((value >> 16) & 0xff);
    buf[3] = (unsigned char)((value >> 24) & 0xff);
}

static uint32_t get_u32_le(const unsigned char *buf)
{
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

static bool write_all(int fd, const void *buf, size_t len)
{
    const char *data = buf;
    while (len > 0) {
        ssize_t written = write(fd, data, len);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (written == 0)
            return false;
        data += written;
        len -= (size_t)written;
    }
    return true;
}

static bool read_all(int fd, void *buf, size_t len)
{
    char *data = buf;
    while (len > 0) {
        ssize_t got = read(fd, data, len);
        if (got < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (got == 0)
            return false;
        data += got;
        len -= (size_t)got;
    }
    return true;
}

static bool send_frame(Discord *discord, uint32_t op, cJSON *payload)
{
    if (!discord_is_connected(discord))
        return false;

    char *text = cJSON_PrintUnformatted(payload);
    if (!text)
        return false;
    size_t len = strlen(text);
    unsigned char header[8];
    put_u32_le(header, op);
    put_u32_le(header + 4, (uint32_t)len);

    bool ok = write_all(discord->fd, header, sizeof(header)) &&
              write_all(discord->fd, text, len);
    if (!ok) {
        log_message(DRP_LOG_DEBUG, "discord", "Failed to write frame (op %u)", op);
        discord->connected = false;
    } else {
        log_message(DRP_LOG_DEBUG, "discord", "sent: %s", text);
    }
    free(text);
    return ok;
}

static bool recv_frame(Discord *discord, uint32_t *op, cJSON **payload)
{
    unsigned char header[8];
    if (!read_all(discord->fd, header, sizeof(header))) {
        discord->connected = false;
        return false;
    }
    *op = get_u32_le(header);
    uint32_t len = get_u32_le(header + 4);
    if (len > MAX_PAYLOAD) {
        log_message(DRP_LOG_ERROR, "discord", "Oversized reply (%u bytes)", len);
        discord->connected = false;
        return false;
    }
    char *text = xmalloc((size_t)len + 1);
    if (!read_all(discord->fd, text, len)) {
        free(text);
        discord->connected = false;
        return false;
    }
    text[len] = '\0';
    *payload = cJSON_ParseWithLength(text, len);
    if (!*payload) {
        log_message(DRP_LOG_ERROR, "discord", "Invalid JSON reply: %s", text);
        free(text);
        return false;
    }
    log_message(DRP_LOG_DEBUG, "discord", "received: %s", text);
    free(text);
    return true;
}

static char *make_nonce(void)
{
    unsigned char bytes[16];
    FILE *urandom = fopen("/dev/urandom", "rb");
    if (urandom) {
        if (fread(bytes, 1, sizeof(bytes), urandom) != sizeof(bytes))
            memset(bytes, 0, sizeof(bytes));
        fclose(urandom);
    } else {
        memset(bytes, 0, sizeof(bytes));
    }
    bytes[6] = (unsigned char)((bytes[6] & 0x0f) | 0x40);
    bytes[8] = (unsigned char)((bytes[8] & 0x3f) | 0x80);

    char nonce[37];
    snprintf(nonce, sizeof(nonce),
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5],
             bytes[6], bytes[7], bytes[8], bytes[9], bytes[10], bytes[11],
             bytes[12], bytes[13], bytes[14], bytes[15]);
    return xstrdup(nonce);
}

static bool send_recv(Discord *discord, cJSON *payload, uint32_t *op, cJSON **reply)
{
    const cJSON *nonce = cJSON_GetObjectItemCaseSensitive(payload, "nonce");
    if (!send_frame(discord, OP_FRAME, payload))
        return false;

    for (int attempt = 0; attempt < 16; attempt++) {
        cJSON *candidate = NULL;
        uint32_t reply_op = 0;
        if (!recv_frame(discord, &reply_op, &candidate))
            return false;
        const cJSON *reply_nonce = cJSON_GetObjectItemCaseSensitive(candidate, "nonce");
        bool matches = (cJSON_IsString(nonce) && cJSON_IsString(reply_nonce) &&
                        strcmp(nonce->valuestring, reply_nonce->valuestring) == 0) ||
                       (!cJSON_IsString(nonce) && !cJSON_IsString(reply_nonce));
        if (matches) {
            *op = reply_op;
            *reply = candidate;
            return true;
        }
        log_message(DRP_LOG_WARNING, "discord", "Ignoring unexpected reply");
        cJSON_Delete(candidate);
    }
    return false;
}

/* Returns a newly allocated base directory path. */
static char *base_runtime_dir(void)
{
    static const char *keys[] = { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const char *value = getenv(keys[i]);
        if (!value || !*value)
            continue;
        /* Snap's Sublime Text sets TMPDIR to <runtime>/snap.sublime-text. */
        const char suffix[] = "snap.sublime-text";
        size_t len = strlen(value);
        if (len >= sizeof(suffix) - 1 &&
            strcmp(value + len - (sizeof(suffix) - 1), suffix) == 0) {
            char *trimmed = xstrdup(value);
            trimmed[len - (sizeof(suffix) - 1)] = '\0';
            return trimmed;
        }
        return xstrdup(value);
    }
    return xstrdup("/tmp");
}

static int connect_to_pipe(void)
{
    static const char *subpaths[] = { "snap.discord", "app/com.discordapp.Discord", "" };
    char *base = base_runtime_dir();

    for (size_t s = 0; s < sizeof(subpaths) / sizeof(subpaths[0]); s++) {
        size_t dir_len = strlen(base) + strlen(subpaths[s]) + 2;
        char *dir = xmalloc(dir_len);
        snprintf(dir, dir_len, "%s/%s", base, subpaths[s]);
        if (access(dir, F_OK) != 0) {
            free(dir);
            continue;
        }

        for (int i = 0; i < 10; i++) {
            size_t path_len = strlen(dir) + 32;
            char *path = xmalloc(path_len);
            snprintf(path, path_len, "%s/discord-ipc-%d", dir, i);
            if (access(path, F_OK) == 0) {
                int fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd >= 0) {
                    struct sockaddr_un addr;
                    memset(&addr, 0, sizeof(addr));
                    addr.sun_family = AF_UNIX;
                    if (strlen(path) < sizeof(addr.sun_path)) {
                        strcpy(addr.sun_path, path);
                        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
                            log_message(DRP_LOG_DEBUG, "discord", "Connected to %s", path);
                            free(path);
                            free(dir);
                            free(base);
                            return fd;
                        }
                    }
                    close(fd);
                }
            }
            free(path);
        }
        free(dir);
    }
    free(base);
    return -1;
}

bool discord_connect(Discord *discord)
{
    if (discord_is_connected(discord))
        return true;

    int fd = connect_to_pipe();
    if (fd < 0) {
        log_message(DRP_LOG_DEBUG, "discord", "No Discord IPC socket found");
        return false;
    }
    struct timeval timeout = { .tv_sec = IO_TIMEOUT_SEC, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    discord->fd = fd;
    discord->connected = true;

    cJSON *hello = cJSON_CreateObject();
    cJSON_AddNumberToObject(hello, "v", 1);
    cJSON_AddStringToObject(hello, "client_id", discord->client_id);
    if (!send_frame(discord, OP_HANDSHAKE, hello)) {
        cJSON_Delete(hello);
        discord_disconnect(discord);
        return false;
    }
    cJSON_Delete(hello);

    bool ready = false;
    for (int attempt = 0; attempt < 8 && !ready; attempt++) {
        cJSON *reply = NULL;
        uint32_t op = 0;
        if (!recv_frame(discord, &op, &reply)) {
            discord_disconnect(discord);
            return false;
        }
        const cJSON *cmd = cJSON_GetObjectItemCaseSensitive(reply, "cmd");
        const cJSON *evt = cJSON_GetObjectItemCaseSensitive(reply, "evt");
        ready = op == OP_FRAME && cJSON_IsString(cmd) &&
                strcmp(cmd->valuestring, "DISPATCH") == 0 &&
                cJSON_IsString(evt) && strcmp(evt->valuestring, "READY") == 0;
        if (!ready)
            log_message(DRP_LOG_DEBUG, "discord", "Ignoring unexpected handshake frame");
        cJSON_Delete(reply);
    }

    if (!ready) {
        discord_disconnect(discord);
        return false;
    }
    log_message(DRP_LOG_INFO, "discord", "Connected to Discord client");
    return true;
}

void discord_disconnect(Discord *discord)
{
    if (discord->fd >= 0) {
        if (discord->connected) {
            cJSON *close = cJSON_CreateObject();
            send_frame(discord, OP_CLOSE, close);
            cJSON_Delete(close);
        }
        close(discord->fd);
        discord->fd = -1;
    }
    discord->connected = false;
}

static bool set_activity_payload(Discord *discord, cJSON *activity, char **error)
{
    cJSON *payload = cJSON_CreateObject();
    cJSON_AddStringToObject(payload, "cmd", "SET_ACTIVITY");
    cJSON *args = cJSON_AddObjectToObject(payload, "args");
    cJSON_AddNumberToObject(args, "pid", (double)getpid());
    if (activity)
        cJSON_AddItemToObject(args, "activity", cJSON_Duplicate(activity, 1));
    char *nonce = make_nonce();
    cJSON_AddStringToObject(payload, "nonce", nonce);

    uint32_t op = 0;
    cJSON *reply = NULL;
    bool ok = send_recv(discord, payload, &op, &reply);
    cJSON_Delete(payload);
    free(nonce);
    if (!ok)
        return false;

    const cJSON *evt = cJSON_GetObjectItemCaseSensitive(reply, "evt");
    if (evt && cJSON_IsString(evt) && strcmp(evt->valuestring, "ERROR") == 0) {
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(reply, "data");
        const cJSON *message = data ? cJSON_GetObjectItemCaseSensitive(data, "message") : NULL;
        if (error)
            *error = (message && cJSON_IsString(message)) ? xstrdup(message->valuestring)
                                                          : xstrdup("unknown error");
    }
    cJSON_Delete(reply);
    return true;
}

bool discord_set_activity(Discord *discord, cJSON *activity, char **error)
{
    return set_activity_payload(discord, activity, error);
}

bool discord_clear_activity(Discord *discord, char **error)
{
    return set_activity_payload(discord, NULL, error);
}
