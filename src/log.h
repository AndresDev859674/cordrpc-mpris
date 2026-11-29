#ifndef DRP_LOG_H
#define DRP_LOG_H

typedef enum {
    DRP_LOG_DEBUG = 0,
    DRP_LOG_INFO,
    DRP_LOG_WARNING,
    DRP_LOG_ERROR,
} LogLevel;

void log_set_level(LogLevel level);
LogLevel log_get_level(void);
LogLevel log_level_from_name(const char *name, LogLevel fallback);
const char *log_level_name(LogLevel level);

void log_message(LogLevel level, const char *module, const char *fmt, ...);

#endif /* DRP_LOG_H */
