#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static LogLevel current_level = DRP_LOG_WARNING;

void log_set_level(LogLevel level)
{
    current_level = level;
}

LogLevel log_get_level(void)
{
    return current_level;
}

LogLevel log_level_from_name(const char *name, LogLevel fallback)
{
    if (!name)
        return fallback;
    if (strcasecmp(name, "DEBUG") == 0)
        return DRP_LOG_DEBUG;
    if (strcasecmp(name, "INFO") == 0)
        return DRP_LOG_INFO;
    if (strcasecmp(name, "WARNING") == 0 || strcasecmp(name, "WARN") == 0)
        return DRP_LOG_WARNING;
    if (strcasecmp(name, "ERROR") == 0)
        return DRP_LOG_ERROR;
    return fallback;
}

const char *log_level_name(LogLevel level)
{
    switch (level) {
    case DRP_LOG_DEBUG:   return "DEBUG";
    case DRP_LOG_INFO:    return "INFO";
    case DRP_LOG_WARNING: return "WARNING";
    case DRP_LOG_ERROR:   return "ERROR";
    }
    return "UNKNOWN";
}

void log_message(LogLevel level, const char *module, const char *fmt, ...)
{
    if (level < current_level)
        return;

    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    char stamp[32];
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm_now);

    fprintf(stderr, "%s | %-8s | ", stamp, log_level_name(level));
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fprintf(stderr, " [%s]\n", module);
    fflush(stderr);
}
