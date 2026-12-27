#ifndef WMDCONFIGURATOR_XRANDR_APPLY_H
#define WMDCONFIGURATOR_XRANDR_APPLY_H

#include <stdbool.h>

typedef struct {
    char output[64];
    bool enabled;
    bool primary;
    char mode[32];     /* z. B. "1920x1080", leer = --auto */
    double rate_hz;    /* > 0.0 -> --rate */
    int pos_x;
    int pos_y;
} DisplayApplyConfig;

/* Wendet die Konfiguration ueber execvp("xrandr", ...) an. Gibt 0 bei Erfolg zurueck. */
int xrandr_apply_config(const DisplayApplyConfig *cfg);

#endif