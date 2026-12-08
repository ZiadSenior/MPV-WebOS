#ifndef MPV_WEBOS_SUBTITLES_H
#define MPV_WEBOS_SUBTITLES_H

#include <stdbool.h>
#include <stdint.h>

bool sub_init(void);
void sub_destroy(void);

void sub_reset_track(void);
bool sub_load_ass_header(const uint8_t *extradata, int extradata_size);
bool sub_load_text_header(void);
bool sub_load_sidecar_file(const char *media_path);

void sub_push_ass_chunk(const char *data, int size, double start_sec, double duration_sec);
void sub_push_text_event(const char *text, double start_sec, double duration_sec);

void sub_set_enabled(bool enabled);
bool sub_is_enabled(void);

void sub_render_gl(double pts_sec, int screen_w, int screen_h);

#endif /* MPV_WEBOS_SUBTITLES_H */
