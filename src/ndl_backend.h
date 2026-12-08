#ifndef MPV_WEBOS_NDL_BACKEND_H
#define MPV_WEBOS_NDL_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NDL_VCODEC_NONE = 0,
    NDL_VCODEC_H264,
    NDL_VCODEC_HEVC,
    NDL_VCODEC_VP9,
    NDL_VCODEC_AV1
} ndl_video_codec_t;

bool ndl_init(const char *app_id);
void ndl_quit(void);

bool ndl_is_available(void);

bool ndl_load(ndl_video_codec_t vcodec, int width, int height, int fps,
              int sample_rate, int channels);
void ndl_unload(void);

bool ndl_play_video(const void *data, unsigned int size, long long pts_ns);
bool ndl_play_audio(const void *pcm_data, unsigned int size, long long pts_ns);

bool ndl_pause(bool paused);
bool ndl_flush(void);
bool ndl_set_display_window(int x, int y, int w, int h, bool fullscreen);

#endif /* MPV_WEBOS_NDL_BACKEND_H */
