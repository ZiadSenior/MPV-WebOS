#ifndef MPV_WEBOS_GL_UI_H
#define MPV_WEBOS_GL_UI_H

#include "player.h"
#include "usb_browser.h"
#include <stdbool.h>

bool gl_ui_init(void);
void gl_ui_destroy(void);

void gl_ui_draw_browser(int screen_w, int screen_h,
                        int active_tab,
                        const usb_list_t *list,
                        int selected_idx,
                        const char *local_ip,
                        int http_port,
                        const char *toast);

void gl_ui_draw_osc(int screen_w, int screen_h,
                    const player_status_t *st,
                    bool show_osc,
                    const char *toast);

#endif /* MPV_WEBOS_GL_UI_H */
