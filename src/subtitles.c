#include "subtitles.h"
#include "log.h"

#include <ass/ass.h>
#include <GLES2/gl2.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *DEFAULT_ASS_HEADER =
    "[Script Info]\n"
    "ScriptType: v4.00+\n"
    "PlayResX: 1920\n"
    "PlayResY: 1080\n"
    "ScaledBorderAndShadow: yes\n"
    "\n"
    "[V4+ Styles]\n"
    "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
    "Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, "
    "Alignment, MarginL, MarginR, MarginV, Encoding\n"
    "Style: Default,sans-serif,60,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,"
    "0,0,0,0,100,100,0,0,1,3,1.5,2,40,40,56,1\n"
    "\n"
    "[Events]\n"
    "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";

static struct {
    pthread_mutex_t lock;
    ASS_Library *lib;
    ASS_Renderer *renderer;
    ASS_Track *track;
    bool enabled;
    bool gl_ready;
    GLuint program;
    GLint a_pos;
    GLint a_uv;
    GLint u_tex;
    GLint u_color;
    GLuint tex;
} g_sub = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .enabled = true
};

static const char *SUB_VS =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char *SUB_FS =
    "precision mediump float;\n"
    "varying vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec4 u_color;\n"
    "void main() {\n"
    "    float a = texture2D(u_tex, v_uv).a;\n"
    "    gl_FragColor = vec4(u_color.rgb, u_color.a * a);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char logbuf[256];
        glGetShaderInfoLog(s, sizeof(logbuf), NULL, logbuf);
        LOG_ERR("Subtitle shader compile error: %s", logbuf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void ensure_gl_resources(void) {
    if (g_sub.gl_ready) return;
    GLuint vs = compile_shader(GL_VERTEX_SHADER, SUB_VS);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, SUB_FS);
    if (!vs || !fs) return;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(prog);
        return;
    }

    g_sub.program = prog;
    g_sub.a_pos = glGetAttribLocation(prog, "a_pos");
    g_sub.a_uv = glGetAttribLocation(prog, "a_uv");
    g_sub.u_tex = glGetUniformLocation(prog, "u_tex");
    g_sub.u_color = glGetUniformLocation(prog, "u_color");

    glGenTextures(1, &g_sub.tex);
    glBindTexture(GL_TEXTURE_2D, g_sub.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g_sub.gl_ready = true;
}

static const char *find_fallback_font(void) {
    static const char *paths[] = {
        "/usr/share/fonts/LGSmartUI-Regular.ttf",
        "/usr/share/fonts/LG_Smart_UI-Regular.ttf",
        "/usr/share/fonts/NotoSans-Regular.ttf",
        "/usr/share/fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        NULL
    };
    for (int i = 0; paths[i]; ++i) {
        if (access(paths[i], R_OK) == 0) {
            return paths[i];
        }
    }
    return NULL;
}

static void ass_msg_cb(int level, const char *fmt, va_list va, void *data) {
    (void)data;
    if (level <= 2) {
        char buf[256];
        vsnprintf(buf, sizeof(buf), fmt, va);
        LOG_WARN("libass: %s", buf);
    }
}

bool sub_init(void) {
    pthread_mutex_lock(&g_sub.lock);
    if (g_sub.lib) {
        pthread_mutex_unlock(&g_sub.lock);
        return true;
    }

    g_sub.lib = ass_library_init();
    if (!g_sub.lib) {
        LOG_ERR("ass_library_init failed");
        pthread_mutex_unlock(&g_sub.lock);
        return false;
    }
    ass_set_message_cb(g_sub.lib, ass_msg_cb, NULL);

    g_sub.renderer = ass_renderer_init(g_sub.lib);
    if (!g_sub.renderer) {
        LOG_ERR("ass_renderer_init failed");
        ass_library_done(g_sub.lib);
        g_sub.lib = NULL;
        pthread_mutex_unlock(&g_sub.lock);
        return false;
    }

    ass_set_frame_size(g_sub.renderer, 1920, 1080);
    ass_set_storage_size(g_sub.renderer, 1920, 1080);
    ass_set_font_scale(g_sub.renderer, 1.0);

    const char *font = find_fallback_font();
    LOG_INFO("libass fallback font: %s", font ? font : "(none)");
    ass_set_fonts(g_sub.renderer, font, "sans-serif", ASS_FONTPROVIDER_NONE, NULL, 1);

    g_sub.enabled = true;
    pthread_mutex_unlock(&g_sub.lock);
    return true;
}

void sub_destroy(void) {
    pthread_mutex_lock(&g_sub.lock);
    if (g_sub.track) {
        ass_free_track(g_sub.track);
        g_sub.track = NULL;
    }
    if (g_sub.renderer) {
        ass_renderer_done(g_sub.renderer);
        g_sub.renderer = NULL;
    }
    if (g_sub.lib) {
        ass_library_done(g_sub.lib);
        g_sub.lib = NULL;
    }
    if (g_sub.gl_ready) {
        glDeleteTextures(1, &g_sub.tex);
        glDeleteProgram(g_sub.program);
        g_sub.gl_ready = false;
    }
    pthread_mutex_unlock(&g_sub.lock);
}

void sub_reset_track(void) {
    pthread_mutex_lock(&g_sub.lock);
    if (g_sub.track) {
        ass_free_track(g_sub.track);
        g_sub.track = NULL;
    }
    pthread_mutex_unlock(&g_sub.lock);
}

bool sub_load_ass_header(const uint8_t *extradata, int extradata_size) {
    pthread_mutex_lock(&g_sub.lock);
    if (!g_sub.lib) {
        pthread_mutex_unlock(&g_sub.lock);
        return false;
    }
    if (g_sub.track) {
        ass_free_track(g_sub.track);
        g_sub.track = NULL;
    }
    g_sub.track = ass_new_track(g_sub.lib);
    if (!g_sub.track) {
        pthread_mutex_unlock(&g_sub.lock);
        return false;
    }
    if (extradata && extradata_size > 0) {
        ass_process_codec_private(g_sub.track, (char *)extradata, extradata_size);
    }
    pthread_mutex_unlock(&g_sub.lock);
    return true;
}

bool sub_load_text_header(void) {
    return sub_load_ass_header((const uint8_t *)DEFAULT_ASS_HEADER,
                               (int)strlen(DEFAULT_ASS_HEADER));
}

static void format_ass_time(double sec, char *out, size_t sz) {
    if (sec < 0.0) sec = 0.0;
    int total_cs = (int)(sec * 100.0 + 0.5);
    int cs = total_cs % 100;
    int total_s = total_cs / 100;
    int s = total_s % 60;
    int m = (total_s / 60) % 60;
    int h = total_s / 3600;
    snprintf(out, sz, "%d:%02d:%02d.%02d", h, m, s, cs);
}

static bool parse_srt_timestamp(const char *line, double *out_start, double *out_end) {
    int h1, m1, s1, ms1, h2, m2, s2, ms2;
    if (sscanf(line, "%d:%d:%d,%d --> %d:%d:%d,%d",
               &h1, &m1, &s1, &ms1, &h2, &m2, &s2, &ms2) == 8 ||
        sscanf(line, "%d:%d:%d.%d --> %d:%d:%d.%d",
               &h1, &m1, &s1, &ms1, &h2, &m2, &s2, &ms2) == 8) {
        *out_start = h1 * 3600.0 + m1 * 60.0 + s1 + ms1 / 1000.0;
        *out_end = h2 * 3600.0 + m2 * 60.0 + s2 + ms2 / 1000.0;
        return true;
    }
    return false;
}

static bool load_srt_file(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    if (!sub_load_text_header()) {
        fclose(fp);
        return false;
    }

    char line[1024];
    char text_buf[2048];
    int state = 0; /* 0=index/seek timestamp, 1=collecting text */
    double start_s = 0.0, end_s = 0.0;
    text_buf[0] = '\0';

    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (state == 0) {
            if (parse_srt_timestamp(line, &start_s, &end_s)) {
                state = 1;
                text_buf[0] = '\0';
            }
        } else {
            if (len == 0) {
                if (text_buf[0]) {
                    sub_push_text_event(text_buf, start_s, end_s - start_s);
                }
                state = 0;
            } else {
                if (text_buf[0]) {
                    strncat(text_buf, "\\N", sizeof(text_buf) - strlen(text_buf) - 1);
                }
                strncat(text_buf, line, sizeof(text_buf) - strlen(text_buf) - 1);
            }
        }
    }
    if (state == 1 && text_buf[0]) {
        sub_push_text_event(text_buf, start_s, end_s - start_s);
    }

    fclose(fp);
    LOG_INFO("Loaded sidecar SRT: %s", path);
    return true;
}

bool sub_load_sidecar_file(const char *media_path) {
    if (!media_path || !media_path[0]) return false;

    const char *dot = strrchr(media_path, '.');
    const char *slash = strrchr(media_path, '/');
    size_t base_len = (dot && (!slash || dot > slash))
                          ? (size_t)(dot - media_path)
                          : strlen(media_path);
    if (base_len + 8 >= 1024) return false;

    char candidate[1024];
    static const char *ass_exts[] = { ".ass", ".ssa", NULL };
    for (int i = 0; ass_exts[i]; ++i) {
        snprintf(candidate, sizeof(candidate), "%.*s%s", (int)base_len, media_path, ass_exts[i]);
        if (access(candidate, R_OK) == 0) {
            pthread_mutex_lock(&g_sub.lock);
            if (g_sub.track) {
                ass_free_track(g_sub.track);
                g_sub.track = NULL;
            }
            g_sub.track = ass_read_file(g_sub.lib, candidate, "UTF-8");
            bool ok = (g_sub.track != NULL);
            pthread_mutex_unlock(&g_sub.lock);
            if (ok) {
                LOG_INFO("Loaded sidecar ASS/SSA: %s", candidate);
                return true;
            }
        }
    }

    snprintf(candidate, sizeof(candidate), "%.*s.srt", (int)base_len, media_path);
    if (access(candidate, R_OK) == 0) {
        return load_srt_file(candidate);
    }
    return false;
}

void sub_push_ass_chunk(const char *data, int size, double start_sec, double duration_sec) {
    if (!data || size <= 0) return;
    pthread_mutex_lock(&g_sub.lock);
    if (!g_sub.track && g_sub.lib) {
        g_sub.track = ass_new_track(g_sub.lib);
        if (g_sub.track) {
            ass_process_codec_private(g_sub.track, (char *)DEFAULT_ASS_HEADER,
                                      (int)strlen(DEFAULT_ASS_HEADER));
        }
    }
    if (g_sub.track) {
        if (size >= 9 && strncmp(data, "Dialogue:", 9) == 0) {
            ass_process_data(g_sub.track, (char *)data, size);
        } else {
            long long start_ms = (long long)(start_sec * 1000.0);
            long long dur_ms = (long long)(duration_sec * 1000.0);
            ass_process_chunk(g_sub.track, (char *)data, size, start_ms, dur_ms);
        }
    }
    pthread_mutex_unlock(&g_sub.lock);
}

void sub_push_text_event(const char *text, double start_sec, double duration_sec) {
    if (!text || !text[0]) return;
    char t0[32], t1[32];
    format_ass_time(start_sec, t0, sizeof(t0));
    format_ass_time(start_sec + (duration_sec > 0.1 ? duration_sec : 2.5), t1, sizeof(t1));

    char line[2200];
    int len = snprintf(line, sizeof(line), "Dialogue: 0,%s,%s,Default,,0,0,0,,%s\n",
                       t0, t1, text);
    if (len > 0) {
        sub_push_ass_chunk(line, len, start_sec, duration_sec);
    }
}

void sub_set_enabled(bool enabled) {
    pthread_mutex_lock(&g_sub.lock);
    g_sub.enabled = enabled;
    pthread_mutex_unlock(&g_sub.lock);
}

bool sub_is_enabled(void) {
    pthread_mutex_lock(&g_sub.lock);
    bool en = g_sub.enabled;
    pthread_mutex_unlock(&g_sub.lock);
    return en;
}

void sub_render_gl(double pts_sec, int screen_w, int screen_h) {
    if (screen_w <= 0 || screen_h <= 0) return;

    pthread_mutex_lock(&g_sub.lock);
    if (!g_sub.enabled || !g_sub.renderer || !g_sub.track) {
        pthread_mutex_unlock(&g_sub.lock);
        return;
    }

    ensure_gl_resources();
    if (!g_sub.gl_ready) {
        pthread_mutex_unlock(&g_sub.lock);
        return;
    }

    ass_set_frame_size(g_sub.renderer, screen_w, screen_h);

    int change = 0;
    long long now_ms = (long long)(pts_sec * 1000.0);
    ASS_Image *img = ass_render_frame(g_sub.renderer, g_sub.track, now_ms, &change);
    if (!img) {
        pthread_mutex_unlock(&g_sub.lock);
        return;
    }

    glUseProgram(g_sub.program);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_sub.tex);
    glUniform1i(g_sub.u_tex, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    static const GLfloat uvs[8] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f
    };
    glEnableVertexAttribArray((GLuint)g_sub.a_pos);
    glEnableVertexAttribArray((GLuint)g_sub.a_uv);
    glVertexAttribPointer((GLuint)g_sub.a_uv, 2, GL_FLOAT, GL_FALSE, 0, uvs);

    for (; img != NULL; img = img->next) {
        if (img->w <= 0 || img->h <= 0 || !img->bitmap) continue;

        /* ASS color is RRGGBBAA where AA is transparency (0=opaque, 255=transparent) */
        float r = (float)((img->color >> 24) & 0xFF) / 255.0f;
        float g = (float)((img->color >> 16) & 0xFF) / 255.0f;
        float b = (float)((img->color >> 8) & 0xFF) / 255.0f;
        float a = 1.0f - (float)(img->color & 0xFF) / 255.0f;
        if (a <= 0.001f) continue;

        /* Upload tightly packed bitmap row-by-row if stride != w */
        if (img->stride == img->w) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, img->w, img->h, 0,
                         GL_ALPHA, GL_UNSIGNED_BYTE, img->bitmap);
        } else {
            uint8_t *packed = (uint8_t *)malloc((size_t)img->w * (size_t)img->h);
            if (!packed) continue;
            for (int row = 0; row < img->h; ++row) {
                memcpy(packed + (size_t)row * (size_t)img->w,
                       img->bitmap + (size_t)row * (size_t)img->stride,
                       (size_t)img->w);
            }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, img->w, img->h, 0,
                         GL_ALPHA, GL_UNSIGNED_BYTE, packed);
            free(packed);
        }

        float x0 = (2.0f * (float)img->dst_x / (float)screen_w) - 1.0f;
        float y0 = 1.0f - (2.0f * (float)img->dst_y / (float)screen_h);
        float x1 = (2.0f * (float)(img->dst_x + img->w) / (float)screen_w) - 1.0f;
        float y1 = 1.0f - (2.0f * (float)(img->dst_y + img->h) / (float)screen_h);

        GLfloat verts[8] = {
            x0, y0,
            x1, y0,
            x0, y1,
            x1, y1
        };

        glUniform4f(g_sub.u_color, r, g, b, a);
        glVertexAttribPointer((GLuint)g_sub.a_pos, 2, GL_FLOAT, GL_FALSE, 0, verts);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    glDisableVertexAttribArray((GLuint)g_sub.a_pos);
    glDisableVertexAttribArray((GLuint)g_sub.a_uv);
    pthread_mutex_unlock(&g_sub.lock);
}
