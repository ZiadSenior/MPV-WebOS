#include "http_control.h"
#include "player.h"
#include "log.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define CMD_QUEUE_CAP 16

static struct {
    pthread_mutex_t lock;
    pthread_t thread;
    bool running;
    int listen_fd;
    int port;
    http_cmd_t queue[CMD_QUEUE_CAP];
    int head;
    int tail;
    int count;
} g_http = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .listen_fd = -1,
    .port = 8099
};

static const char *REMOTE_HTML =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>MPV for webOS Remote</title>"
"<style>"
"body{font-family:system-ui,sans-serif;background:#11131a;color:#eee;margin:0;padding:20px;max-width:520px;margin:auto;}"
"h1{font-size:20px;color:#b88cff;margin-top:0;}"
".card{background:#1b1f2b;border-radius:12px;padding:16px;margin-bottom:16px;}"
"input{width:100%;box-sizing:border-box;padding:12px;border-radius:8px;border:1px solid #353b50;background:#0e1017;color:#fff;font-size:15px;margin-bottom:10px;}"
"button{background:#7b42dc;color:#fff;border:none;border-radius:8px;padding:12px 14px;font-size:15px;font-weight:600;cursor:pointer;}"
"button:active{opacity:.8;}"
".grid{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;}"
".btn-sec{background:#2b3144;}"
".btn-stop{background:#b83b4d;}"
"#status{font-size:14px;color:#b7bfd6;line-height:1.5;word-break:break-word;}"
"</style></head><body>"
"<h1>MPV for webOS - Remote</h1>"
"<div class='card'>"
"<input id='url' type='url' placeholder='Paste http:// or https:// video/HLS URL...'>"
"<button style='width:100%' onclick='playUrl()'>Play on TV</button>"
"</div>"
"<div class='card'><div id='status'>Loading status...</div></div>"
"<div class='card grid'>"
"<button class='btn-sec' onclick='cmd(\"/api/seek\",\"delta=-60\")'>-60s</button>"
"<button onclick='cmd(\"/api/pause\",\"\")'>Play/Pause</button>"
"<button class='btn-sec' onclick='cmd(\"/api/seek\",\"delta=60\")'>+60s</button>"
"<button class='btn-sec' onclick='cmd(\"/api/seek\",\"delta=-10\")'>-10s</button>"
"<button class='btn-stop' onclick='cmd(\"/api/stop\",\"\")'>Stop</button>"
"<button class='btn-sec' onclick='cmd(\"/api/seek\",\"delta=10\")'>+10s</button>"
"<button class='btn-sec' onclick='cmd(\"/api/audio\",\"\")'>Audio Track</button>"
"<button class='btn-sec' onclick='cmd(\"/api/sub\",\"\")'>Sub Track</button>"
"<div></div></div>"
"<script>"
"async function playUrl(){const u=document.getElementById('url').value.trim();if(!u)return;await cmd('/api/play','url='+encodeURIComponent(u));}"
"async function cmd(p,b){await fetch(p,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});setTimeout(refresh,250);}"
"function fmt(s){s=Math.max(0,Math.floor(s||0));const h=Math.floor(s/3600),m=Math.floor((s%3600)/60),x=s%60;return (h?h+':':'')+String(m).padStart(2,'0')+':'+String(x).padStart(2,'0');}"
"async function refresh(){try{const r=await fetch('/api/status');const d=await r.json();document.getElementById('status').innerHTML='<b>State:</b> '+d.state+'<br><b>Title:</b> '+(d.title||'-')+'<br><b>Time:</b> '+fmt(d.pos)+' / '+fmt(d.dur)+(d.err?'<br><span style=color:#ff7b8a>'+d.err+'</span>':'');}catch(e){}}"
"setInterval(refresh,1500);refresh();"
"</script></body></html>";

static void enqueue_cmd(const http_cmd_t *cmd) {
    pthread_mutex_lock(&g_http.lock);
    if (g_http.count < CMD_QUEUE_CAP) {
        g_http.queue[g_http.tail] = *cmd;
        g_http.tail = (g_http.tail + 1) % CMD_QUEUE_CAP;
        g_http.count++;
    }
    pthread_mutex_unlock(&g_http.lock);
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, char *dst, size_t dst_sz) {
    size_t di = 0;
    for (size_t si = 0; src[si] && di + 1 < dst_sz; ++si) {
        if (src[si] == '+') {
            dst[di++] = ' ';
        } else if (src[si] == '%' && hex_val(src[si + 1]) >= 0 && hex_val(src[si + 2]) >= 0) {
            dst[di++] = (char)((hex_val(src[si + 1]) << 4) | hex_val(src[si + 2]));
            si += 2;
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

static void extract_form_param(const char *body, const char *key, char *out, size_t out_sz) {
    out[0] = '\0';
    size_t klen = strlen(key);
    const char *p = body;
    while (p && *p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *val = p + klen + 1;
            const char *amp = strchr(val, '&');
            size_t raw_len = amp ? (size_t)(amp - val) : strlen(val);
            char raw[1200];
            if (raw_len >= sizeof(raw)) raw_len = sizeof(raw) - 1;
            memcpy(raw, val, raw_len);
            raw[raw_len] = '\0';
            url_decode(raw, out, out_sz);
            return;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
}

static void json_escape(const char *src, char *dst, size_t dst_sz) {
    size_t di = 0;
    for (size_t si = 0; src[si] && di + 2 < dst_sz; ++si) {
        char c = src[si];
        if (c == '"' || c == '\\') {
            dst[di++] = '\\';
            dst[di++] = c;
        } else if ((unsigned char)c >= 0x20) {
            dst[di++] = c;
        }
    }
    dst[di] = '\0';
}

static void send_response(int fd, const char *status, const char *ctype, const char *body) {
    char hdr[512];
    int blen = (int)strlen(body);
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %s\r\n"
                        "Content-Type: %s\r\n"
                        "Content-Length: %d\r\n"
                        "Connection: close\r\n"
                        "Access-Control-Allow-Origin: *\r\n\r\n",
                        status, ctype, blen);
    if (hlen > 0) (void)write(fd, hdr, (size_t)hlen);
    if (blen > 0) (void)write(fd, body, (size_t)blen);
}

static void handle_client(int client_fd) {
    char req[4096];
    ssize_t n = read(client_fd, req, sizeof(req) - 1);
    if (n <= 0) {
        close(client_fd);
        return;
    }
    req[n] = '\0';

    char method[16] = {0};
    char path[256] = {0};
    if (sscanf(req, "%15s %255s", method, path) != 2) {
        close(client_fd);
        return;
    }

    const char *body = strstr(req, "\r\n\r\n");
    body = body ? (body + 4) : "";

    if (strcmp(method, "GET") == 0 && strcmp(path, "/") == 0) {
        send_response(client_fd, "200 OK", "text/html; charset=utf-8", REMOTE_HTML);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/status") == 0) {
        player_status_t st;
        player_get_status(&st);
        const char *sname = "idle";
        switch (st.state) {
            case PLAYER_LOADING: sname = "loading"; break;
            case PLAYER_PLAYING: sname = "playing"; break;
            case PLAYER_PAUSED:  sname = "paused"; break;
            case PLAYER_EOF:     sname = "eof"; break;
            case PLAYER_ERROR:   sname = "error"; break;
            default:             sname = "idle"; break;
        }
        char esc_title[512], esc_err[512];
        json_escape(st.title, esc_title, sizeof(esc_title));
        json_escape(st.error_msg, esc_err, sizeof(esc_err));
        char json[1280];
        snprintf(json, sizeof(json),
                 "{\"state\":\"%s\",\"pos\":%.2f,\"dur\":%.2f,\"title\":\"%s\",\"err\":\"%s\"}",
                 sname, st.position_sec, st.duration_sec, esc_title, esc_err);
        send_response(client_fd, "200 OK", "application/json", json);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/play") == 0) {
        http_cmd_t cmd = { .type = HTTP_CMD_PLAY_URL };
        extract_form_param(body, "url", cmd.url, sizeof(cmd.url));
        if (cmd.url[0]) {
            enqueue_cmd(&cmd);
            send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
        } else {
            send_response(client_fd, "400 Bad Request", "application/json", "{\"ok\":false}");
        }
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/pause") == 0) {
        http_cmd_t cmd = { .type = HTTP_CMD_TOGGLE_PAUSE };
        enqueue_cmd(&cmd);
        send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/stop") == 0) {
        http_cmd_t cmd = { .type = HTTP_CMD_STOP };
        enqueue_cmd(&cmd);
        send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/seek") == 0) {
        char delta_str[32];
        extract_form_param(body, "delta", delta_str, sizeof(delta_str));
        http_cmd_t cmd = { .type = HTTP_CMD_SEEK_REL, .seek_delta = atof(delta_str) };
        enqueue_cmd(&cmd);
        send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/audio") == 0) {
        http_cmd_t cmd = { .type = HTTP_CMD_CYCLE_AUDIO };
        enqueue_cmd(&cmd);
        send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sub") == 0) {
        http_cmd_t cmd = { .type = HTTP_CMD_CYCLE_SUB };
        enqueue_cmd(&cmd);
        send_response(client_fd, "200 OK", "application/json", "{\"ok\":true}");
    } else {
        send_response(client_fd, "404 Not Found", "text/plain", "Not Found");
    }

    close(client_fd);
}

static void *http_thread_main(void *arg) {
    (void)arg;
    while (g_http.running) {
        struct pollfd pfd = { .fd = g_http.listen_fd, .events = POLLIN };
        int rc = poll(&pfd, 1, 250);
        if (rc <= 0) continue;
        int cfd = accept(g_http.listen_fd, NULL, NULL);
        if (cfd >= 0) {
            handle_client(cfd);
        }
    }
    return NULL;
}

bool http_control_start(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        LOG_WARN("HTTP remote socket() failed: %s", strerror(errno));
        return false;
    }

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
        LOG_WARN("HTTP remote bind/listen on port %d failed: %s", port, strerror(errno));
        close(fd);
        return false;
    }

    g_http.listen_fd = fd;
    g_http.port = port;
    g_http.running = true;
    if (pthread_create(&g_http.thread, NULL, http_thread_main, NULL) != 0) {
        g_http.running = false;
        close(fd);
        g_http.listen_fd = -1;
        return false;
    }

    LOG_INFO("HTTP web remote listening on port %d", port);
    return true;
}

void http_control_stop(void) {
    if (!g_http.running) return;
    g_http.running = false;
    pthread_join(g_http.thread, NULL);
    if (g_http.listen_fd >= 0) {
        close(g_http.listen_fd);
        g_http.listen_fd = -1;
    }
}

bool http_control_poll_cmd(http_cmd_t *out_cmd) {
    if (!out_cmd) return false;
    pthread_mutex_lock(&g_http.lock);
    if (g_http.count == 0) {
        pthread_mutex_unlock(&g_http.lock);
        return false;
    }
    *out_cmd = g_http.queue[g_http.head];
    g_http.head = (g_http.head + 1) % CMD_QUEUE_CAP;
    g_http.count--;
    pthread_mutex_unlock(&g_http.lock);
    return true;
}

void http_get_local_ip(char *out_buf, size_t out_sz) {
    snprintf(out_buf, out_sz, "TV-IP");
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return;

    struct sockaddr_in remote;
    memset(&remote, 0, sizeof(remote));
    remote.sin_family = AF_INET;
    remote.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);

    if (connect(sock, (struct sockaddr *)&remote, sizeof(remote)) == 0) {
        struct sockaddr_in local;
        socklen_t len = sizeof(local);
        if (getsockname(sock, (struct sockaddr *)&local, &len) == 0) {
            inet_ntop(AF_INET, &local.sin_addr, out_buf, (socklen_t)out_sz);
        }
    }
    close(sock);
}
