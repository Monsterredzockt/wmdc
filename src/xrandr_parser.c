#define _POSIX_C_SOURCE 200809L
#include "xrandr_parser.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *trim_leading(char *s) {
    while (*s && isspace((unsigned char)*s)) {
        s++;
    }
    return s;
}

static int ensure_monitor_capacity(DisplayLayout *layout) {
    if (layout->count < layout->capacity) {
        return 0;
    }
    int next_cap = (layout->capacity == 0) ? 4 : layout->capacity * 2;
    MonitorInfo *next = realloc(layout->monitors, (size_t)next_cap * sizeof(MonitorInfo));
    if (!next) {
        return -1;
    }
    layout->monitors = next;
    layout->capacity = next_cap;
    return 0;
}

static int ensure_mode_capacity(MonitorInfo *mon) {
    if (mon->mode_count < mon->mode_capacity) {
        return 0;
    }
    int next_cap = (mon->mode_capacity == 0) ? 16 : mon->mode_capacity * 2;
    DisplayMode *next = realloc(mon->modes, (size_t)next_cap * sizeof(DisplayMode));
    if (!next) {
        return -1;
    }
    mon->modes = next;
    mon->mode_capacity = next_cap;
    return 0;
}

static void parse_geometry_if_present(MonitorInfo *mon, const char *rest) {
    const char *p = rest;
    while (*p) {
        int w = 0, h = 0, x = 0, y = 0, n = 0;
        if (sscanf(p, "%dx%d+%d+%d%n", &w, &h, &x, &y, &n) == 4 && w > 0 && h > 0) {
            mon->enabled = true;
            mon->width = w;
            mon->height = h;
            mon->x = x;
            mon->y = y;
            return;
        }
        p++;
    }
}

static int parse_mode_line(MonitorInfo *mon, const char *line) {
    char res[32] = {0};
    int w = 0, h = 0;
    if (sscanf(line, "%31s", res) != 1) {
        return 0;
    }
    if (sscanf(res, "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0) {
        return 0;
    }

    if (ensure_mode_capacity(mon) != 0) {
        return -1;
    }

    DisplayMode *mode = &mon->modes[mon->mode_count];
    memset(mode, 0, sizeof(*mode));
    snprintf(mode->name, sizeof(mode->name), "%s", res);
    mode->width = w;
    mode->height = h;

    const char *p = line;
    while (*p && !isspace((unsigned char)*p)) {
        p++;
    }

    double best_rate = 0.0;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (!*p) {
            break;
        }

        double rate = 0.0;
        int consumed = 0;
        if (sscanf(p, "%lf%n", &rate, &consumed) == 1 && consumed > 0) {
            const char *flags = p + consumed;
            bool cur = false;
            bool pref = false;
            while (*flags && !isspace((unsigned char)*flags)) {
                if (*flags == '*') {
                    cur = true;
                    mon->enabled = true;
                } else if (*flags == '+') {
                    pref = true;
                }
                flags++;
            }
            if (cur || best_rate == 0.0) {
                best_rate = rate;
            }
            if (cur) {
                mode->is_current = true;
            }
            if (pref) {
                mode->is_preferred = true;
            }
            p = flags;
        } else {
            while (*p && !isspace((unsigned char)*p)) {
                p++;
            }
        }
    }

    mode->refresh_hz = best_rate;
    mon->mode_count++;
    return 0;
}

int xrandr_query_layout(DisplayLayout *layout) {
    if (!layout) {
        return -1;
    }
    memset(layout, 0, sizeof(*layout));

    FILE *fp = popen("xrandr --query", "r");
    if (!fp) {
        return -1;
    }

    char line[1024];
    MonitorInfo *current_mon = NULL;
    int rc = 0;

    while (fgets(line, sizeof(line), fp) != NULL) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }

        if (len == 0) {
            continue;
        }

        if (isspace((unsigned char)line[0])) {
            if (current_mon) {
                const char *trimmed = trim_leading(line);
                if (parse_mode_line(current_mon, trimmed) != 0) {
                    rc = -1;
                    break;
                }
            }
            continue;
        }

        char name[64] = {0};
        char status[32] = {0};
        if (sscanf(line, "%63s %31s", name, status) >= 2) {
            if (strcmp(status, "connected") == 0 || strcmp(status, "disconnected") == 0) {
                if (ensure_monitor_capacity(layout) != 0) {
                    rc = -1;
                    break;
                }
                current_mon = &layout->monitors[layout->count];
                memset(current_mon, 0, sizeof(*current_mon));
                snprintf(current_mon->name, sizeof(current_mon->name), "%s", name);
                current_mon->connected = (strcmp(status, "connected") == 0);
                current_mon->primary = (strstr(line, " primary ") != NULL);

                if (current_mon->connected) {
                    parse_geometry_if_present(current_mon, line);
                }
                layout->count++;
            } else {
                current_mon = NULL;
            }
        }
    }

    int status = pclose(fp);
    if (status == -1) {
        rc = -1;
    }

    if (rc != 0) {
        xrandr_free_layout(layout);
        return -1;
    }
    return 0;
}

void xrandr_free_layout(DisplayLayout *layout) {
    if (!layout) {
        return;
    }
    for (int i = 0; i < layout->count; i++) {
        free(layout->monitors[i].modes);
        layout->monitors[i].modes = NULL;
        layout->monitors[i].mode_count = 0;
        layout->monitors[i].mode_capacity = 0;
    }
    free(layout->monitors);
    layout->monitors = NULL;
    layout->count = 0;
    layout->capacity = 0;
}