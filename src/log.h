#ifndef MPV_WEBOS_LOG_H
#define MPV_WEBOS_LOG_H

#include <stdio.h>
#include <time.h>

static inline void mpv_log_prefix(const char *level) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_now;
    localtime_r(&ts.tv_sec, &tm_now);
    fprintf(stderr, "[%02d:%02d:%02d.%03ld][%s] ",
            tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec,
            ts.tv_nsec / 1000000L, level);
}

#define LOG_INFO(fmt, ...) do { mpv_log_prefix("INFO"); fprintf(stderr, fmt "\n", ##__VA_ARGS__); fflush(stderr); } while (0)
#define LOG_WARN(fmt, ...) do { mpv_log_prefix("WARN"); fprintf(stderr, fmt "\n", ##__VA_ARGS__); fflush(stderr); } while (0)
#define LOG_ERR(fmt, ...)  do { mpv_log_prefix("ERR "); fprintf(stderr, fmt "\n", ##__VA_ARGS__); fflush(stderr); } while (0)

#ifdef NDEBUG
#define LOG_DBG(fmt, ...) do {} while (0)
#else
#define LOG_DBG(fmt, ...)  do { mpv_log_prefix("DBG "); fprintf(stderr, fmt "\n", ##__VA_ARGS__); fflush(stderr); } while (0)
#endif

#endif /* MPV_WEBOS_LOG_H */
