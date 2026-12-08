#ifndef MPV_WEBOS_PLAYER_H
#define MPV_WEBOS_PLAYER_H

#include <stdbool.h>

#define PLAYER_MAX_TRACKS 16

typedef enum {
    PLAYER_IDLE = 0,
    PLAYER_LOADING,
    PLAYER_PLAYING,
    PLAYER_PAUSED,
    PLAYER_EOF,
    PLAYER_ERROR
} player_state_t;

typedef struct {
    int stream_index;
    char label[96];
} player_track_t;

typedef struct {
    player_state_t state;
    double position_sec;
    double duration_sec;
    char title[256];
    char url[1024];
    char error_msg[256];
    char video_info[128];

    int audio_track_count;
    int active_audio_idx;
    player_track_t audio_tracks[PLAYER_MAX_TRACKS];

    int sub_track_count;
    int active_sub_idx; /* -1 = none/sidecar */
    player_track_t sub_tracks[PLAYER_MAX_TRACKS];
    bool has_sidecar_sub;
} player_status_t;

bool player_init(void);
void player_shutdown(void);

bool player_open(const char *url, const char *title);
void player_stop(void);
void player_toggle_pause(void);
void player_set_paused(bool paused);
void player_seek_rel(double delta_sec);
void player_seek_abs(double target_sec);
void player_cycle_audio(void);
void player_cycle_subtitle(void);

void player_get_status(player_status_t *out_status);

#endif /* MPV_WEBOS_PLAYER_H */
