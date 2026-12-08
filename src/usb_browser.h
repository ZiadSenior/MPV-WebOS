#ifndef MPV_WEBOS_USB_BROWSER_H
#define MPV_WEBOS_USB_BROWSER_H

#include <stdbool.h>
#include <stdint.h>

#define USB_MAX_ENTRIES 512

typedef struct {
    char name[256];
    char path[1024];
    bool is_dir;
    uint64_t size_bytes;
} usb_entry_t;

typedef struct {
    usb_entry_t entries[USB_MAX_ENTRIES];
    int count;
    char current_dir[1024];
    bool is_root;
} usb_list_t;

void usb_scan_root(usb_list_t *list);
bool usb_open_dir(usb_list_t *list, const char *dir_path);
bool usb_go_up(usb_list_t *list);
bool usb_load_m3u(const char *m3u_path, usb_list_t *list);

#endif /* MPV_WEBOS_USB_BROWSER_H */
