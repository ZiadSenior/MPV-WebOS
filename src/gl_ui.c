#include "gl_ui.h"
#include "log.h"

#include <GLES2/gl2.h>
#include <stdio.h>
#include <string.h>

/* Compact 8x8 ASCII bitmap font for printable ASCII 0x20..0x7E (95 glyphs) */
static const uint8_t FONT8X8[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /*   */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* ! */
    {0x36,0x36,0x24,0x00,0x00,0x00,0x00,0x00}, /* " */
    {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, /* # */
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, /* $ */
    {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, /* % */
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, /* & */
    {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, /* ' */
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, /* ( */
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, /* ) */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* * */
    {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, /* + */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, /* , */
    {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, /* - */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, /* . */
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, /* / */
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, /* 0 */
    {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, /* 1 */
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, /* 2 */
    {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, /* 3 */
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, /* 4 */
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, /* 5 */
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, /* 6 */
    {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, /* 7 */
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, /* 8 */
    {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, /* 9 */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, /* : */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, /* ; */
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, /* < */
    {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, /* = */
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, /* > */
    {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, /* ? */
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, /* @ */
    {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, /* A */
    {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, /* B */
    {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, /* C */
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, /* D */
    {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, /* E */
    {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, /* F */
    {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, /* G */
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, /* H */
    {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* I */
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, /* J */
    {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, /* K */
    {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, /* L */
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, /* M */
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, /* N */
    {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, /* O */
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, /* P */
    {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, /* Q */
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, /* R */
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, /* S */
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* T */
    {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, /* U */
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* V */
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, /* W */
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, /* X */
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, /* Y */
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, /* Z */
    {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00}, /* [ */
    {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, /* \ */
    {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, /* ] */
    {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, /* ^ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, /* _ */
    {0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00}, /* ` */
    {0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00}, /* a */
    {0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00}, /* b */
    {0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00}, /* c */
    {0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00}, /* d */
    {0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00}, /* e */
    {0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00}, /* f */
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F}, /* g */
    {0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00}, /* h */
    {0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00}, /* i */
    {0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E}, /* j */
    {0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00}, /* k */
    {0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* l */
    {0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00}, /* m */
    {0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00}, /* n */
    {0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00}, /* o */
    {0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F}, /* p */
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78}, /* q */
    {0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00}, /* r */
    {0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00}, /* s */
    {0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00}, /* t */
    {0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00}, /* u */
    {0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* v */
    {0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00}, /* w */
    {0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00}, /* x */
    {0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F}, /* y */
    {0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00}, /* z */
    {0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00}, /* { */
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, /* | */
    {0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00}, /* } */
    {0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00}  /* ~ */
};

static struct {
    bool ready;
    GLuint rect_prog;
    GLint rect_a_pos;
    GLint rect_u_color;

    GLuint text_prog;
    GLint text_a_pos;
    GLint text_a_uv;
    GLint text_u_tex;
    GLint text_u_color;
    GLuint font_tex;
} g_ui;

static const char *RECT_VS =
    "attribute vec2 a_pos;\n"
    "void main() {\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char *RECT_FS =
    "precision mediump float;\n"
    "uniform vec4 u_color;\n"
    "void main() {\n"
    "    gl_FragColor = u_color;\n"
    "}\n";

static const char *TEXT_VS =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char *TEXT_FS =
    "precision mediump float;\n"
    "varying vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec4 u_color;\n"
    "void main() {\n"
    "    float a = texture2D(u_tex, v_uv).a;\n"
    "    gl_FragColor = vec4(u_color.rgb, u_color.a * a);\n"
    "}\n";

static GLuint make_program(const char *vs_src, const char *fs_src) {
    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vs_src, NULL);
    glCompileShader(vs);

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fs_src, NULL);
    glCompileShader(fs);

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
        return 0;
    }
    return prog;
}

static void build_font_atlas(void) {
    /* 16 cols x 6 rows of 8x8 glyphs = 128 x 48 texture */
    uint8_t atlas[48 * 128];
    memset(atlas, 0, sizeof(atlas));

    for (int g = 0; g < 95; ++g) {
        int col = g % 16;
        int row = g / 16;
        for (int y = 0; y < 8; ++y) {
            uint8_t bits = FONT8X8[g][y];
            for (int x = 0; x < 8; ++x) {
                if (bits & (1u << x)) {
                    int ax = col * 8 + x;
                    int ay = row * 8 + y;
                    atlas[ay * 128 + ax] = 255;
                }
            }
        }
    }

    glGenTextures(1, &g_ui.font_tex);
    glBindTexture(GL_TEXTURE_2D, g_ui.font_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 128, 48, 0,
                 GL_ALPHA, GL_UNSIGNED_BYTE, atlas);
}

bool gl_ui_init(void) {
    if (g_ui.ready) return true;
    g_ui.rect_prog = make_program(RECT_VS, RECT_FS);
    g_ui.text_prog = make_program(TEXT_VS, TEXT_FS);
    if (!g_ui.rect_prog || !g_ui.text_prog) {
        LOG_ERR("Failed to compile UI shaders");
        return false;
    }

    g_ui.rect_a_pos = glGetAttribLocation(g_ui.rect_prog, "a_pos");
    g_ui.rect_u_color = glGetUniformLocation(g_ui.rect_prog, "u_color");

    g_ui.text_a_pos = glGetAttribLocation(g_ui.text_prog, "a_pos");
    g_ui.text_a_uv = glGetAttribLocation(g_ui.text_prog, "a_uv");
    g_ui.text_u_tex = glGetUniformLocation(g_ui.text_prog, "u_tex");
    g_ui.text_u_color = glGetUniformLocation(g_ui.text_prog, "u_color");

    build_font_atlas();
    g_ui.ready = true;
    return true;
}

void gl_ui_destroy(void) {
    if (!g_ui.ready) return;
    glDeleteTextures(1, &g_ui.font_tex);
    glDeleteProgram(g_ui.rect_prog);
    glDeleteProgram(g_ui.text_prog);
    g_ui.ready = false;
}

static void draw_rect(int sw, int sh, float x, float y, float w, float h,
                      float r, float g, float b, float a) {
    float x0 = (2.0f * x / (float)sw) - 1.0f;
    float y0 = 1.0f - (2.0f * y / (float)sh);
    float x1 = (2.0f * (x + w) / (float)sw) - 1.0f;
    float y1 = 1.0f - (2.0f * (y + h) / (float)sh);

    GLfloat verts[8] = {
        x0, y0,
        x1, y0,
        x0, y1,
        x1, y1
    };

    glUseProgram(g_ui.rect_prog);
    glUniform4f(g_ui.rect_u_color, r, g, b, a);
    glEnableVertexAttribArray((GLuint)g_ui.rect_a_pos);
    glVertexAttribPointer((GLuint)g_ui.rect_a_pos, 2, GL_FLOAT, GL_FALSE, 0, verts);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray((GLuint)g_ui.rect_a_pos);
}

static void draw_text(int sw, int sh, float x, float y, float scale,
                      float r, float g, float b, float a, const char *txt) {
    if (!txt || !txt[0]) return;
    glUseProgram(g_ui.text_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_ui.font_tex);
    glUniform1i(g_ui.text_u_tex, 0);
    glUniform4f(g_ui.text_u_color, r, g, b, a);

    glEnableVertexAttribArray((GLuint)g_ui.text_a_pos);
    glEnableVertexAttribArray((GLuint)g_ui.text_a_uv);

    float adv = 8.0f * scale;
    float gw = 8.0f * scale;
    float gh = 8.0f * scale;
    float cx = x;

    for (size_t i = 0; txt[i]; ++i) {
        unsigned char c = (unsigned char)txt[i];
        if (c < 0x20 || c > 0x7E) c = '?';
        int idx = (int)(c - 0x20);
        int col = idx % 16;
        int row = idx / 16;

        float u0 = (float)(col * 8) / 128.0f;
        float v0 = (float)(row * 8) / 48.0f;
        float u1 = (float)(col * 8 + 8) / 128.0f;
        float v1 = (float)(row * 8 + 8) / 48.0f;

        float x0 = (2.0f * cx / (float)sw) - 1.0f;
        float y0 = 1.0f - (2.0f * y / (float)sh);
        float x1 = (2.0f * (cx + gw) / (float)sw) - 1.0f;
        float y1 = 1.0f - (2.0f * (y + gh) / (float)sh);

        GLfloat verts[8] = { x0, y0, x1, y0, x0, y1, x1, y1 };
        GLfloat uvs[8]   = { u0, v0, u1, v0, u0, v1, u1, v1 };

        glVertexAttribPointer((GLuint)g_ui.text_a_pos, 2, GL_FLOAT, GL_FALSE, 0, verts);
        glVertexAttribPointer((GLuint)g_ui.text_a_uv, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        cx += adv;
        if (cx + gw > (float)sw - 24.0f) break;
    }

    glDisableVertexAttribArray((GLuint)g_ui.text_a_pos);
    glDisableVertexAttribArray((GLuint)g_ui.text_a_uv);
}

static void format_time_hms(double sec, char *out, size_t sz) {
    if (sec < 0.0) sec = 0.0;
    int s = (int)sec;
    int h = s / 3600;
    int m = (s / 60) % 60;
    int rem = s % 60;
    snprintf(out, sz, "%02d:%02d:%02d", h, m, rem);
}

static void draw_toast(int w, int h, const char *toast) {
    if (!toast || !toast[0]) return;
    float tw = (float)strlen(toast) * 24.0f + 40.0f;
    if (tw > (float)w - 80.0f) tw = (float)w - 80.0f;
    draw_rect(w, h, 40.0f, 36.0f, tw, 56.0f, 0.06f, 0.07f, 0.11f, 0.90f);
    draw_rect(w, h, 40.0f, 36.0f, 6.0f, 56.0f, 0.61f, 0.39f, 0.91f, 1.0f);
    draw_text(w, h, 62.0f, 52.0f, 3.0f, 0.96f, 0.97f, 1.0f, 1.0f, toast);
}

void gl_ui_draw_browser(int screen_w, int screen_h,
                        int active_tab,
                        const usb_list_t *list,
                        int selected_idx,
                        const char *local_ip,
                        int http_port,
                        const char *toast) {
    if (!g_ui.ready) return;

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    /* Background */
    draw_rect(screen_w, screen_h, 0, 0, (float)screen_w, (float)screen_h,
              0.07f, 0.08f, 0.11f, 1.0f);

    /* Header bar */
    draw_rect(screen_w, screen_h, 0, 0, (float)screen_w, 110.0f,
              0.10f, 0.12f, 0.17f, 1.0f);
    draw_rect(screen_w, screen_h, 60.0f, 26.0f, 12.0f, 56.0f,
              0.61f, 0.39f, 0.91f, 1.0f);
    draw_text(screen_w, screen_h, 90.0f, 38.0f, 4.0f, 0.96f, 0.96f, 1.0f, 1.0f, "MPV for webOS");

    /* Tabs */
    float tab0_x = 640.0f;
    float tab1_x = 980.0f;
    if (active_tab == 0) {
        draw_rect(screen_w, screen_h, tab0_x, 24.0f, 310.0f, 60.0f, 0.50f, 0.28f, 0.80f, 1.0f);
        draw_rect(screen_w, screen_h, tab1_x, 24.0f, 370.0f, 60.0f, 0.15f, 0.18f, 0.25f, 1.0f);
    } else {
        draw_rect(screen_w, screen_h, tab0_x, 24.0f, 310.0f, 60.0f, 0.15f, 0.18f, 0.25f, 1.0f);
        draw_rect(screen_w, screen_h, tab1_x, 24.0f, 370.0f, 60.0f, 0.50f, 0.28f, 0.80f, 1.0f);
    }
    draw_text(screen_w, screen_h, tab0_x + 30.0f, 42.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f, "USB Drives");
    draw_text(screen_w, screen_h, tab1_x + 28.0f, 42.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f, "Network Streams");

    /* Subheader path */
    draw_rect(screen_w, screen_h, 0, 110.0f, (float)screen_w, 52.0f,
              0.085f, 0.098f, 0.14f, 1.0f);
    if (list) {
        draw_text(screen_w, screen_h, 60.0f, 126.0f, 2.5f, 0.68f, 0.73f, 0.84f, 1.0f,
                  list->current_dir);
    }

    /* File / Stream list */
    const int visible_rows = 12;
    const float row_h = 64.0f;
    const float list_y = 182.0f;
    int start_idx = 0;
    if (selected_idx >= visible_rows) {
        start_idx = selected_idx - visible_rows + 1;
    }

    if (!list || list->count == 0) {
        const char *empty_msg = (active_tab == 0)
            ? "No USB drives or video files found under /tmp/usb."
            : "No stream entries found in streams.m3u.";
        draw_text(screen_w, screen_h, 80.0f, 260.0f, 3.0f, 0.70f, 0.74f, 0.82f, 1.0f, empty_msg);
        draw_text(screen_w, screen_h, 80.0f, 315.0f, 2.5f, 0.58f, 0.63f, 0.72f, 1.0f,
                  "Tip: Paste any http/https stream URL using the Web Remote below.");
    } else {
        for (int r = 0; r < visible_rows && (start_idx + r) < list->count; ++r) {
            int idx = start_idx + r;
            const usb_entry_t *e = &list->entries[idx];
            float ry = list_y + (float)r * (row_h + 4.0f);
            bool sel = (idx == selected_idx);

            if (sel) {
                draw_rect(screen_w, screen_h, 52.0f, ry, (float)screen_w - 104.0f, row_h,
                          0.36f, 0.22f, 0.56f, 0.95f);
                draw_rect(screen_w, screen_h, 52.0f, ry, 8.0f, row_h,
                          0.75f, 0.55f, 1.0f, 1.0f);
            } else if (r % 2 == 0) {
                draw_rect(screen_w, screen_h, 52.0f, ry, (float)screen_w - 104.0f, row_h,
                          0.10f, 0.115f, 0.16f, 0.75f);
            }

            const char *tag = e->is_dir ? "[DIR]" : (active_tab == 1 ? "[URL]" : "[VID]");
            draw_text(screen_w, screen_h, 76.0f, ry + 20.0f, 3.0f,
                      e->is_dir ? 0.95f : 0.65f,
                      e->is_dir ? 0.80f : 0.88f,
                      e->is_dir ? 0.40f : 1.0f,
                      1.0f, tag);

            char label[128];
            snprintf(label, sizeof(label), "%s", e->name);
            draw_text(screen_w, screen_h, 220.0f, ry + 20.0f, 3.0f,
                      1.0f, 1.0f, 1.0f, 1.0f, label);

            if (!e->is_dir && e->size_bytes > 0) {
                char szbuf[32];
                double mb = (double)e->size_bytes / (1024.0 * 1024.0);
                if (mb >= 1024.0) {
                    snprintf(szbuf, sizeof(szbuf), "%.2f GB", mb / 1024.0);
                } else {
                    snprintf(szbuf, sizeof(szbuf), "%.0f MB", mb);
                }
                draw_text(screen_w, screen_h, (float)screen_w - 250.0f, ry + 22.0f, 2.5f,
                          0.75f, 0.80f, 0.90f, 1.0f, szbuf);
            }
        }
    }

    /* Footer bar */
    draw_rect(screen_w, screen_h, 0, (float)screen_h - 76.0f, (float)screen_w, 76.0f,
              0.10f, 0.12f, 0.17f, 1.0f);
    char footer[256];
    snprintf(footer, sizeof(footer),
             "OK: Open/Play  |  Left/Right: Switch Tab  |  Back: Parent  |  Web Remote: http://%s:%d",
             local_ip ? local_ip : "TV-IP", http_port);
    draw_text(screen_w, screen_h, 56.0f, (float)screen_h - 48.0f, 2.5f,
              0.78f, 0.82f, 0.92f, 1.0f, footer);

    draw_toast(screen_w, screen_h, toast);
}

void gl_ui_draw_osc(int screen_w, int screen_h,
                    const player_status_t *st,
                    bool show_osc,
                    const char *toast) {
    if (!g_ui.ready || !st) return;

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    if (st->state == PLAYER_ERROR) {
        draw_rect(screen_w, screen_h, 240.0f, (float)screen_h * 0.42f,
                  (float)screen_w - 480.0f, 150.0f, 0.12f, 0.06f, 0.08f, 0.94f);
        draw_text(screen_w, screen_h, 280.0f, (float)screen_h * 0.42f + 28.0f, 3.0f,
                  1.0f, 0.45f, 0.50f, 1.0f, "Playback Error");
        draw_text(screen_w, screen_h, 280.0f, (float)screen_h * 0.42f + 82.0f, 2.5f,
                  0.95f, 0.95f, 0.95f, 1.0f, st->error_msg);
        return;
    }

    if (show_osc || st->state == PLAYER_LOADING || st->state == PLAYER_PAUSED) {
        float bar_h = 172.0f;
        float bar_y = (float)screen_h - bar_h - 24.0f;
        float bar_x = 40.0f;
        float bar_w = (float)screen_w - 80.0f;

        draw_rect(screen_w, screen_h, bar_x, bar_y, bar_w, bar_h,
                  0.06f, 0.07f, 0.11f, 0.86f);

        /* Title + codec badge */
        draw_text(screen_w, screen_h, bar_x + 28.0f, bar_y + 22.0f, 3.0f,
                  0.98f, 0.98f, 1.0f, 1.0f, st->title[0] ? st->title : "Playing");
        if (st->video_info[0]) {
            draw_text(screen_w, screen_h, bar_x + bar_w - 520.0f, bar_y + 26.0f, 2.5f,
                      0.72f, 0.78f, 0.90f, 1.0f, st->video_info);
        }

        /* Progress bar */
        float pb_x = bar_x + 28.0f;
        float pb_y = bar_y + 74.0f;
        float pb_w = bar_w - 56.0f;
        float pb_h = 14.0f;
        draw_rect(screen_w, screen_h, pb_x, pb_y, pb_w, pb_h, 0.24f, 0.27f, 0.36f, 1.0f);

        double frac = 0.0;
        if (st->duration_sec > 0.1) {
            frac = st->position_sec / st->duration_sec;
            if (frac < 0.0) frac = 0.0;
            if (frac > 1.0) frac = 1.0;
        }
        float fill_w = (float)(pb_w * frac);
        draw_rect(screen_w, screen_h, pb_x, pb_y, fill_w, pb_h, 0.61f, 0.39f, 0.91f, 1.0f);
        draw_rect(screen_w, screen_h, pb_x + fill_w - 6.0f, pb_y - 4.0f, 12.0f, pb_h + 8.0f,
                  1.0f, 1.0f, 1.0f, 1.0f);

        /* Time + state + track badges */
        char tpos[32], tdur[32], time_str[80];
        format_time_hms(st->position_sec, tpos, sizeof(tpos));
        format_time_hms(st->duration_sec, tdur, sizeof(tdur));
        const char *state_tag = (st->state == PLAYER_LOADING) ? "LOADING" :
                                (st->state == PLAYER_PAUSED)  ? "PAUSED"  : "PLAYING";
        snprintf(time_str, sizeof(time_str), "[%s]  %s / %s", state_tag, tpos, tdur);
        draw_text(screen_w, screen_h, bar_x + 28.0f, bar_y + 114.0f, 2.5f,
                  0.92f, 0.94f, 1.0f, 1.0f, time_str);

        char tracks_str[160];
        const char *aud_lbl = (st->active_audio_idx >= 0 && st->active_audio_idx < st->audio_track_count)
                                  ? st->audio_tracks[st->active_audio_idx].label : "none";
        const char *sub_lbl = (st->active_sub_idx >= 0 && st->active_sub_idx < st->sub_track_count)
                                  ? st->sub_tracks[st->active_sub_idx].label
                                  : (st->has_sidecar_sub ? "sidecar" : "off");
        snprintf(tracks_str, sizeof(tracks_str),
                 "A:%s  |  S:%s  |  [OK] Pause  [L/R] Seek  [Back] Stop",
                 aud_lbl, sub_lbl);
        draw_text(screen_w, screen_h, bar_x + 500.0f, bar_y + 116.0f, 2.0f,
                  0.74f, 0.78f, 0.88f, 1.0f, tracks_str);
    }

    draw_toast(screen_w, screen_h, toast);
}
