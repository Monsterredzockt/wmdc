#ifndef WMDCONFIGURATOR_XRANDR_PARSER_H
#define WMDCONFIGURATOR_XRANDR_PARSER_H

#include <stdbool.h>

typedef struct {
    char name[32];      /* z. B. "1920x1080" */
    int width;
    int height;
    double refresh_hz;  /* z. B. 60.0 */
    bool is_current;
    bool is_preferred;
} DisplayMode;

typedef struct {
    char name[64];          /* z. B. "eDP-1" */
    bool connected;
    bool primary;
    bool enabled;
    int x;
    int y;
    int width;
    int height;
    DisplayMode *modes;
    int mode_count;
    int mode_capacity;
} MonitorInfo;

typedef struct {
    MonitorInfo *monitors;
    int count;
    int capacity;
} DisplayLayout;

/* Fuehrt `xrandr --query` aus und parst das Ergebnis. Gibt 0 bei Erfolg zurueck. */
int xrandr_query_layout(DisplayLayout *layout);

/* Gibt dynamisch allozierten Speicher frei. */
void xrandr_free_layout(DisplayLayout *layout);

#endif