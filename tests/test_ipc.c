/* Verifies the Discord IPC client against a fake local IPC server. */
#include <cjson/cJSON.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/discord.h"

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

static uint32_t get_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_u32(unsigned char *p, uint32_t value)
{
    p[0] = (unsigned char)(value & 0xff);
    p[1] = (unsigned char)((value >> 8) & 0xff);
    p[2] = (unsigned char)((value >> 16) & 0xff);
    p[3] = (unsigned char)((value >> 24) & 0xff);
}

static bool read_frame(int fd, uint32_t *op, cJSON **payload)
{
    unsigned char header[8];
    size_t done = 0;
    while (done < sizeof(header)) {
        ssize_t got = read(fd, header + done, sizeof(header) - done);
        if (got <= 0)
            return false;
        done += (size_t)got;
    }
    *op = get_u32(header);
    uint32_t length = get_u32(header + 4);
    if (length > 65536)
        return false;
    char *text = malloc(length + 1);
    done = 0;
    while (done < length) {
        ssize_t got = read(fd, text + done, length - done);
        if (got <= 0) {
            free(text);
            return false;
        }
        done += (size_t)got;
    }
    text[length] = '\0';
    *payload = cJSON_Parse(text);
    free(text);
    return *payload != NULL;
}

static void write_frame(int fd, uint32_t op, const char *payload)
{
    unsigned char header[8];
    size_t length = strlen(payload);
    put_u32(header, op);
    put_u32(header + 4, (uint32_t)length);
    (void)!write(fd, header, sizeof(header));
    (void)!write(fd, payload, length);
}

static void run_server(int listener)
{
    alarm(15);
    int fd = accept(listener, NULL, NULL);
    if (fd < 0)
        _exit(2);
    struct timeval timeout = { .tv_sec = 5, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    uint32_t op = 99;
    cJSON *hello = NULL;
    if (!read_frame(fd, &op, &hello))
        _exit(3);
    const cJSON *client_id = cJSON_GetObjectItemCaseSensitive(hello, "client_id");
    if (op != 0 || !cJSON_IsString(client_id) ||
        strcmp(client_id->valuestring, "test-client") != 0)
        _exit(4);
    cJSON_Delete(hello);
    write_frame(fd, 1, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\",\"data\":{},\"nonce\":null}");

    cJSON *request = NULL;
    if (!read_frame(fd, &op, &request))
        _exit(5);
    const cJSON *cmd = cJSON_GetObjectItemCaseSensitive(request, "cmd");
    const cJSON *nonce = cJSON_GetObjectItemCaseSensitive(request, "nonce");
    const cJSON *args = cJSON_GetObjectItemCaseSensitive(request, "args");
    const cJSON *activity = args ? cJSON_GetObjectItemCaseSensitive(args, "activity") : NULL;
    const cJSON *details = activity ? cJSON_GetObjectItemCaseSensitive(activity, "details") : NULL;
    if (op != 1 || !cJSON_IsString(cmd) || strcmp(cmd->valuestring, "SET_ACTIVITY") != 0 ||
        !cJSON_IsString(nonce) || !cJSON_IsString(details) ||
        strcmp(details->valuestring, "Test track") != 0)
        _exit(6);

    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "cmd", "SET_ACTIVITY");
    cJSON_AddStringToObject(reply, "evt", "SUCCESS");
    cJSON_AddItemToObject(reply, "nonce", cJSON_Duplicate(nonce, 1));
    char *text = cJSON_PrintUnformatted(reply);
    write_frame(fd, 1, text);
    free(text);
    cJSON_Delete(reply);
    cJSON_Delete(request);
    close(fd);
    _exit(0);
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    char dir[] = "/tmp/drp-ipc-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 1;
    }
    setenv("XDG_RUNTIME_DIR", dir, 1);

    struct sockaddr_un address;
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    char path[sizeof(address.sun_path)];
    snprintf(path, sizeof(path), "%s/discord-ipc-0", dir);

    int listener = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listener < 0) {
        perror("socket");
        return 1;
    }
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
    if (bind(listener, (struct sockaddr *)&address, sizeof(address)) != 0 ||
        listen(listener, 1) != 0) {
        perror("bind/listen");
        return 1;
    }

    pid_t child = fork();
    if (child == 0)
        run_server(listener);

    Discord discord;
    discord_init(&discord, "test-client");
    CHECK(discord_connect(&discord));
    CHECK(discord_is_connected(&discord));

    cJSON *activity = cJSON_CreateObject();
    cJSON_AddStringToObject(activity, "details", "Test track");
    char *error = NULL;
    CHECK(discord_set_activity(&discord, activity, &error));
    CHECK(error == NULL);
    free(error);
    cJSON_Delete(activity);

    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    discord_free(&discord);
    close(listener);
    unlink(path);
    rmdir(dir);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
