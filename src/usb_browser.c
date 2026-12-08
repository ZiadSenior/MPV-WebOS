#include "usb_browser.h"
#include "log.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static bool is_video_file(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    static const char *exts[] = {
        ".mkv", ".mp4", ".m4v", ".ts", ".m2ts", ".webm",
        ".avi", ".mov", ".flv", ".mpg", ".mpeg", ".wmv",
        ".m3u8", NULL
    };
    char low[16];
    size_t i = 0;
    for (; dot[i] && i + 1 < sizeof(low); ++i) {
        low[i] = (char)tolower((unsigned char)dot[i]);
    }
    low[i] = '\0';
    for (int e = 0; exts[e]; ++e) {
        if (strcmp(low, exts[e]) == 0) return true;
    }
    return false;
}

static int cmp_entries(const void *a, const void *b) {
    const usb_entry_t *ea = (const usb_entry_t *)a;
    const usb_entry_t *eb = (const usb_entry_t *)b;
    if (ea->is_dir != eb->is_dir) {
        return ea->is_dir ? -1 : 1;
    }
    return strcasecmp(ea->name, eb->name);
}

static void add_entry(usb_list_t *list, const char *name, const char *path,
                      bool is_dir, uint64_t size_bytes) {
    if (list->count >= USB_MAX_ENTRIES) return;
    usb_entry_t *e = &list->entries[list->count++];
    snprintf(e->name, sizeof(e->name), "%s", name);
    snprintf(e->path, sizeof(e->path), "%s", path);
    e->is_dir = is_dir;
    e->size_bytes = size_bytes;
}

static bool dir_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void usb_scan_root(usb_list_t *list) {
    memset(list, 0, sizeof(*list));
    list->is_root = true;

    const char *base_root = dir_exists("/tmp/usb") ? "/tmp/usb" :
                            dir_exists("/media")   ? "/media"   : ".";
    snprintf(list->current_dir, sizeof(list->current_dir), "%s", base_root);

    DIR *d = opendir(base_root);
    if (!d) return;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char sub_path[1024];
        snprintf(sub_path, sizeof(sub_path), "%s/%s", base_root, ent->d_name);

        struct stat st;
        if (stat(sub_path, &st) != 0) continue;

        if (S_ISDIR(st.st_mode) && strcmp(base_root, "/tmp/usb") == 0) {
            /* webOS mounts USB partitions under /tmp/usb/sda/sda1 etc. */
            DIR *subd = opendir(sub_path);
            bool added_partition = false;
            if (subd) {
                struct dirent *part;
                while ((part = readdir(subd)) != NULL) {
                    if (part->d_name[0] == '.') continue;
                    char part_path[1024];
                    snprintf(part_path, sizeof(part_path), "%s/%s", sub_path, part->d_name);
                    struct stat pst;
                    if (stat(part_path, &pst) == 0 && S_ISDIR(pst.st_mode)) {
                        char label[256];
                        snprintf(label, sizeof(label), "USB %s (%s)", part->d_name, ent->d_name);
                        add_entry(list, label, part_path, true, 0);
                        added_partition = true;
                    }
                }
                closedir(subd);
            }
            if (!added_partition) {
                add_entry(list, ent->d_name, sub_path, true, 0);
            }
        } else if (S_ISDIR(st.st_mode)) {
            add_entry(list, ent->d_name, sub_path, true, 0);
        } else if (S_ISREG(st.st_mode) && is_video_file(ent->d_name)) {
            add_entry(list, ent->d_name, sub_path, false, (uint64_t)st.st_size);
        }
    }
    closedir(d);

    if (list->count > 1) {
        qsort(list->entries, (size_t)list->count, sizeof(usb_entry_t), cmp_entries);
    }
}

bool usb_open_dir(usb_list_t *list, const char *dir_path) {
    if (!dir_path || !dir_path[0]) return false;
    DIR *d = opendir(dir_path);
    if (!d) {
        LOG_WARN("Cannot open directory: %s", dir_path);
        return false;
    }

    memset(list, 0, sizeof(*list));
    snprintf(list->current_dir, sizeof(list->current_dir), "%s", dir_path);
    list->is_root = (strcmp(dir_path, "/tmp/usb") == 0 ||
                     strcmp(dir_path, "/media") == 0 ||
                     strcmp(dir_path, ".") == 0);

    if (!list->is_root) {
        add_entry(list, ".. (Parent Folder)", "..", true, 0);
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            add_entry(list, ent->d_name, full, true, 0);
        } else if (S_ISREG(st.st_mode) && is_video_file(ent->d_name)) {
            add_entry(list, ent->d_name, full, false, (uint64_t)st.st_size);
        }
    }
    closedir(d);

    int sort_start = (!list->is_root && list->count > 0) ? 1 : 0;
    if (list->count - sort_start > 1) {
        qsort(&list->entries[sort_start], (size_t)(list->count - sort_start),
              sizeof(usb_entry_t), cmp_entries);
    }
    return true;
}

bool usb_go_up(usb_list_t *list) {
    if (list->is_root) return false;
    if (strncmp(list->current_dir, "/tmp/usb/", 9) == 0) {
        /* If inside /tmp/usb/sda/sda1, return straight to USB root */
        const char *p = list->current_dir + 9;
        const char *slash1 = strchr(p, '/');
        if (!slash1 || !strchr(slash1 + 1, '/')) {
            usb_scan_root(list);
            return true;
        }
    }
    char parent[1024];
    snprintf(parent, sizeof(parent), "%s", list->current_dir);
    char *last = strrchr(parent, '/');
    if (!last || last == parent) {
        usb_scan_root(list);
        return true;
    }
    *last = '\0';
    if (strcmp(parent, "/tmp/usb") == 0 || strcmp(parent, "/media") == 0) {
        usb_scan_root(list);
        return true;
    }
    return usb_open_dir(list, parent);
}

bool usb_load_m3u(const char *m3u_path, usb_list_t *list) {
    memset(list, 0, sizeof(*list));
    list->is_root = true;
    snprintf(list->current_dir, sizeof(list->current_dir), "%s",
             m3u_path ? m3u_path : "streams.m3u");

    FILE *fp = fopen(m3u_path, "rb");
    if (!fp) {
        LOG_WARN("Could not open M3U playlist: %s", m3u_path);
        return false;
    }

    char line[1024];
    char pending_title[256] = {0};
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0) continue;
        if (strncmp(line, "#EXTINF:", 8) == 0) {
            const char *comma = strchr(line, ',');
            if (comma && comma[1]) {
                snprintf(pending_title, sizeof(pending_title), "%s", comma + 1);
            }
            continue;
        }
        if (line[0] == '#') continue;

        const char *name = pending_title[0] ? pending_title : line;
        add_entry(list, name, line, false, 0);
        pending_title[0] = '\0';
    }
    fclose(fp);
    return true;
}
