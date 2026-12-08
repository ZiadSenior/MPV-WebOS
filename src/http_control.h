#ifndef MPV_WEBOS_HTTP_CONTROL_H
#define MPV_WEBOS_HTTP_CONTROL_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    HTTP_CMD_NONE = 0,
    HTTP_CMD_PLAY_URL,
    HTTP_CMD_TOGGLE_PAUSE,
    HTTP_CMD_SEEK_REL,
    HTTP_CMD_STOP,
    HTTP_CMD_CYCLE_AUDIO,
    HTTP_CMD_CYCLE_SUB
} http_cmd_type_t;

typedef struct {
    http_cmd_type_t type;
    char url[1024];
    double seek_delta;
} http_cmd_t;

bool http_control_start(int port);
void http_control_stop(void);
bool http_control_poll_cmd(http_cmd_t *out_cmd);
void http_get_local_ip(char *out_buf, size_t out_sz);

#endif /* MPV_WEBOS_HTTP_CONTROL_H */
