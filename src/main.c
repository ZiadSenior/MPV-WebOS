#include "gl_ui.h"
#include "http_control.h"
#include "log.h"
#include "ndl_backend.h"
#include "player.h"
#include "subtitles.h"
#include "usb_browser.h"

#include <GLES2/gl2.h>
#include <SDL.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define APP_ID          "org.webosbrew.mpv"
#define HTTP_PORT       8099
#define OSC_TIMEOUT_MS  4000
#define TOAST_TIMEOUT_MS 2500

/* LG webOS SDL keycodes for remote Back and Color keys */
#define WEBOS_KEY_BACK   461
#define WEBOS_KEY_RED    403
#define WEBOS_KEY_GREEN  404
#define WEBOS_KEY_YELLOW 405
#define WEBOS_KEY_BLUE   406

static volatile sig_atomic_t g_sig_quit = 0;

static void on_signal(int sig) {
    (void)sig;
    g_sig_quit = 1;
}

typedef struct {
    int active_tab; /* 0 = USB, 1 = Network Streams */
    usb_list_t usb_list;
    usb_list_t net_list;
    int usb_sel;
    int net_sel;
    bool in_playback;
    Uint32 osc_until_ms;
    char toast[160];
    Uint32 toast_until_ms;
    char local_ip[64];
} app_state_t;

static void show_toast(app_state_t *app, const char *msg) {
    snprintf(app->toast, sizeof(app->toast), "%s", msg);
    app->toast_until_ms = SDL_GetTicks() + TOAST_TIMEOUT_MS;
}

static void show_osc(app_state_t *app) {
    app->osc_until_ms = SDL_GetTicks() + OSC_TIMEOUT_MS;
}

static usb_list_t *current_list(app_state_t *app) {
    return (app->active_tab == 0) ? &app->usb_list : &app->net_list;
}

static int *current_sel(app_state_t *app) {
    return (app->active_tab == 0) ? &app->usb_sel : &app->net_sel;
}

static void clamp_sel(app_state_t *app) {
    usb_list_t *lst = current_list(app);
    int *sel = current_sel(app);
    if (lst->count <= 0) {
        *sel = 0;
    } else if (*sel < 0) {
        *sel = 0;
    } else if (*sel >= lst->count) {
        *sel = lst->count - 1;
    }
}

static void start_media(app_state_t *app, const char *url, const char *title) {
    if (!url || !url[0]) return;
    if (player_open(url, title)) {
        app->in_playback = true;
        show_osc(app);
        show_toast(app, title && title[0] ? title : "Loading stream...");
    }
}

static bool is_back_key(SDL_Keycode sym) {
    return sym == SDLK_ESCAPE ||
           sym == SDLK_AC_BACK ||
           sym == (SDL_Keycode)WEBOS_KEY_BACK;
}

static void handle_browser_key(app_state_t *app, SDL_Keycode sym) {
    usb_list_t *lst = current_list(app);
    int *sel = current_sel(app);

    if (sym == SDLK_UP) {
        if (lst->count > 0) {
            *sel = (*sel - 1 + lst->count) % lst->count;
        }
    } else if (sym == SDLK_DOWN) {
        if (lst->count > 0) {
            *sel = (*sel + 1) % lst->count;
        }
    } else if (sym == SDLK_LEFT || sym == SDLK_RIGHT) {
        app->active_tab = 1 - app->active_tab;
        if (app->active_tab == 0 && app->usb_list.is_root) {
            usb_scan_root(&app->usb_list);
        } else if (app->active_tab == 1) {
            usb_load_m3u("streams.m3u", &app->net_list);
        }
        clamp_sel(app);
    } else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SELECT) {
        if (lst->count > 0 && *sel >= 0 && *sel < lst->count) {
            const usb_entry_t *e = &lst->entries[*sel];
            if (e->is_dir) {
                if (strcmp(e->path, "..") == 0) {
                    usb_go_up(lst);
                } else {
                    usb_open_dir(lst, e->path);
                }
                *sel = 0;
            } else {
                start_media(app, e->path, e->name);
            }
        }
    } else if (is_back_key(sym)) {
        if (app->active_tab == 0 && !app->usb_list.is_root) {
            usb_go_up(&app->usb_list);
            app->usb_sel = 0;
        } else if (sym == SDLK_ESCAPE) {
            g_sig_quit = 1;
        }
    } else if (sym == SDLK_r || sym == (SDL_Keycode)WEBOS_KEY_BLUE) {
        usb_scan_root(&app->usb_list);
        usb_load_m3u("streams.m3u", &app->net_list);
        clamp_sel(app);
        show_toast(app, "Refreshed media lists");
    }
}

static void handle_playback_key(app_state_t *app, SDL_Keycode sym) {
    show_osc(app);

    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SELECT ||
        sym == SDLK_SPACE || sym == SDLK_p || sym == SDLK_AUDIOPLAY) {
        player_toggle_pause();
    } else if (sym == SDLK_LEFT) {
        player_seek_rel(-10.0);
        show_toast(app, "Seek -10s");
    } else if (sym == SDLK_RIGHT) {
        player_seek_rel(10.0);
        show_toast(app, "Seek +10s");
    } else if (sym == SDLK_UP) {
        player_seek_rel(60.0);
        show_toast(app, "Seek +60s");
    } else if (sym == SDLK_DOWN) {
        player_seek_rel(-60.0);
        show_toast(app, "Seek -60s");
    } else if (sym == SDLK_a || sym == SDLK_F1 || sym == (SDL_Keycode)WEBOS_KEY_RED) {
        player_cycle_audio();
        show_toast(app, "Switched audio track");
    } else if (sym == SDLK_s || sym == SDLK_F2 || sym == (SDL_Keycode)WEBOS_KEY_GREEN) {
        player_cycle_subtitle();
        show_toast(app, "Switched subtitle track");
    } else if (sym == SDLK_v || sym == SDLK_F3 || sym == (SDL_Keycode)WEBOS_KEY_YELLOW) {
        bool en = !sub_is_enabled();
        sub_set_enabled(en);
        show_toast(app, en ? "Subtitles: ON" : "Subtitles: OFF");
    } else if (is_back_key(sym) || sym == SDLK_AUDIOSTOP) {
        player_stop();
        app->in_playback = false;
        show_toast(app, "Playback stopped");
    }
}

static void process_http_commands(app_state_t *app) {
    http_cmd_t cmd;
    while (http_control_poll_cmd(&cmd)) {
        switch (cmd.type) {
            case HTTP_CMD_PLAY_URL:
                start_media(app, cmd.url, cmd.url);
                break;
            case HTTP_CMD_TOGGLE_PAUSE:
                if (app->in_playback) {
                    player_toggle_pause();
                    show_osc(app);
                }
                break;
            case HTTP_CMD_SEEK_REL:
                if (app->in_playback) {
                    player_seek_rel(cmd.seek_delta);
                    show_osc(app);
                }
                break;
            case HTTP_CMD_STOP:
                player_stop();
                app->in_playback = false;
                break;
            case HTTP_CMD_CYCLE_AUDIO:
                if (app->in_playback) {
                    player_cycle_audio();
                    show_osc(app);
                }
                break;
            case HTTP_CMD_CYCLE_SUB:
                if (app->in_playback) {
                    player_cycle_subtitle();
                    show_osc(app);
                }
                break;
            default:
                break;
        }
    }
}

int main(int argc, char *argv[]) {
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    LOG_INFO("Starting MPV for webOS v0.1.0");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        LOG_ERR("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

#if MPV_WEBOS_TARGET
    int init_w = 1920, init_h = 1080;
    Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_SHOWN;
#else
    int init_w = 1280, init_h = 720;
    Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN;
#endif

    SDL_Window *window = SDL_CreateWindow(
        "MPV for webOS",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        init_w, init_h, win_flags);
    if (!window) {
        LOG_ERR("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
    if (!gl_ctx) {
        LOG_ERR("SDL_GL_CreateContext failed: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    if (!ndl_init(APP_ID)) {
        LOG_WARN("ndl_init failed; continuing without hardware decode");
    }
    if (!gl_ui_init() || !sub_init() || !player_init()) {
        LOG_ERR("Subsystem initialization failed");
        player_shutdown();
        sub_destroy();
        gl_ui_destroy();
        ndl_quit();
        SDL_GL_DeleteContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    http_control_start(HTTP_PORT);

    app_state_t app;
    memset(&app, 0, sizeof(app));
    usb_scan_root(&app.usb_list);
    usb_load_m3u("streams.m3u", &app.net_list);
    http_get_local_ip(app.local_ip, sizeof(app.local_ip));

    if (argc > 1 && argv[1][0] && argv[1][0] != '{') {
        start_media(&app, argv[1], argv[1]);
    }

    while (!g_sig_quit) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                g_sig_quit = 1;
            } else if (ev.type == SDL_KEYDOWN) {
                if (app.in_playback) {
                    handle_playback_key(&app, ev.key.keysym.sym);
                } else {
                    handle_browser_key(&app, ev.key.keysym.sym);
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && app.in_playback) {
                show_osc(&app);
            }
        }

        process_http_commands(&app);

        Uint32 now = SDL_GetTicks();
        if (app.toast[0] && (Sint32)(now - app.toast_until_ms) >= 0) {
            app.toast[0] = '\0';
        }

        int w = 1920, h = 1080;
        SDL_GL_GetDrawableSize(window, &w, &h);
        glViewport(0, 0, w, h);

        if (app.in_playback) {
            player_status_t st;
            player_get_status(&st);

            if (st.state == PLAYER_EOF) {
                app.in_playback = false;
                show_toast(&app, "Finished playback");
            }

            /* Punch-through transparent framebuffer so NDL hardware video plane is visible */
            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            sub_render_gl(st.position_sec, w, h);
            bool osc_visible = ((Sint32)(app.osc_until_ms - now) > 0);
            gl_ui_draw_osc(w, h, &st, osc_visible, app.toast);
        } else {
            glClearColor(0.07f, 0.08f, 0.11f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            gl_ui_draw_browser(w, h, app.active_tab, current_list(&app),
                               *current_sel(&app), app.local_ip, HTTP_PORT, app.toast);
        }

        SDL_GL_SwapWindow(window);
        SDL_Delay(16);
    }

    LOG_INFO("Shutting down MPV for webOS");
    player_stop();
    player_shutdown();
    http_control_stop();
    sub_destroy();
    gl_ui_destroy();
    ndl_quit();

    SDL_GL_DeleteContext(gl_ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
