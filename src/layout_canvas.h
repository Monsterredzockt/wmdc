#ifndef WMDCONFIGURATOR_LAYOUT_CANVAS_H
#define WMDCONFIGURATOR_LAYOUT_CANVAS_H

#include "xrandr_parser.h"
#include <WINGs/WINGs.h>
#include <stdbool.h>

typedef struct {
    int monitor_index;
    int x;
    int y;
    int width;
    int height;
    bool enabled;
    bool primary;
} LayoutBox;

typedef void (*LayoutChangedCallback)(int monitor_index, int new_x, int new_y, void *userdata);

typedef struct LayoutCanvas LayoutCanvas;

LayoutCanvas *layout_canvas_create(WMScreen *scr, WMWidget *parent, int x, int y, int w, int h);
void layout_canvas_destroy(LayoutCanvas *canvas);

void layout_canvas_set_layout(LayoutCanvas *canvas, const DisplayLayout *layout, int selected_index);
void layout_canvas_set_selected(LayoutCanvas *canvas, int selected_index);
void layout_canvas_set_on_change(LayoutCanvas *canvas, LayoutChangedCallback cb, void *userdata);
void layout_canvas_redraw(LayoutCanvas *canvas);
void layout_canvas_realize(LayoutCanvas *canvas);

#endif