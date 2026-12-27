#include "layout_canvas.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BOXES 16
#define SNAP_PX   14

struct LayoutCanvas {
    WMScreen *scr;
    Display *dpy;
    WMFrame *frame;
    Window win;
    GC gc;

    int width;
    int height;

    LayoutBox boxes[MAX_BOXES];
    int box_count;
    int selected_index;

    bool dragging;
    int drag_box;
    int drag_offset_x;
    int drag_offset_y;

    double scale;
    int origin_x;
    int origin_y;

    LayoutChangedCallback on_change;
    void *userdata;
};

static void compute_transform(LayoutCanvas *c) {
    int min_x = 0, min_y = 0, max_x = 1920, max_y = 1080;
    bool has_any = false;

    for (int i = 0; i < c->box_count; i++) {
        const LayoutBox *b = &c->boxes[i];
        if (!b->enabled || b->width <= 0 || b->height <= 0) {
            continue;
        }
        if (!has_any) {
            min_x = b->x;
            min_y = b->y;
            max_x = b->x + b->width;
            max_y = b->y + b->height;
            has_any = true;
        } else {
            if (b->x < min_x) min_x = b->x;
            if (b->y < min_y) min_y = b->y;
            if (b->x + b->width > max_x) max_x = b->x + b->width;
            if (b->y + b->height > max_y) max_y = b->y + b->height;
        }
    }

    int span_w = (max_x - min_x) > 0 ? (max_x - min_x) : 1920;
    int span_h = (max_y - min_y) > 0 ? (max_y - min_y) : 1080;

    int pad = 24;
    double sx = (double)(c->width - 2 * pad) / (double)span_w;
    double sy = (double)(c->height - 2 * pad) / (double)span_h;
    c->scale = (sx < sy) ? sx : sy;
    if (c->scale <= 0.0) c->scale = 0.05;

    int drawn_w = (int)(span_w * c->scale);
    int drawn_h = (int)(span_h * c->scale);
    c->origin_x = (c->width - drawn_w) / 2 - (int)(min_x * c->scale);
    c->origin_y = (c->height - drawn_h) / 2 - (int)(min_y * c->scale);
}

static void box_to_rect(const LayoutCanvas *c, const LayoutBox *b, int *rx, int *ry, int *rw, int *rh) {
    *rx = c->origin_x + (int)(b->x * c->scale);
    *ry = c->origin_y + (int)(b->y * c->scale);
    *rw = (int)(b->width * c->scale);
    *rh = (int)(b->height * c->scale);
    if (*rw < 36) *rw = 36;
    if (*rh < 28) *rh = 28;
}

static void snap_box(LayoutCanvas *c, int idx) {
    LayoutBox *cur = &c->boxes[idx];
    int snap_world = (int)(SNAP_PX / (c->scale > 0.001 ? c->scale : 0.1));

    int cur_l = cur->x;
    int cur_r = cur->x + cur->width;
    int cur_t = cur->y;
    int cur_b = cur->y + cur->height;

    int best_dx = snap_world + 1;
    int target_x = cur->x;

    int best_dy = snap_world + 1;
    int target_y = cur->y;

    for (int i = 0; i < c->box_count; i++) {
        if (i == idx || !c->boxes[i].enabled) continue;
        const LayoutBox *o = &c->boxes[i];
        int o_l = o->x;
        int o_r = o->x + o->width;
        int o_t = o->y;
        int o_b = o->y + o->height;

        /* Horizontales Einrasten (Kanten aneinander) */
        int cand_x[4][2] = {
            {o_r, o_r - cur_l},            /* rechts an links */
            {o_l - cur->width, o_l - cur_r},/* links an rechts */
            {o_l, o_l - cur_l},            /* links bündig */
            {o_r - cur->width, o_r - cur_r} /* rechts bündig */
        };
        for (int k = 0; k < 4; k++) {
            int diff = cand_x[k][1];
            int adiff = diff < 0 ? -diff : diff;
            if (adiff <= snap_world && adiff < best_dx) {
                best_dx = adiff;
                target_x = cand_x[k][0];
            }
        }

        /* Vertikales Einrasten */
        int cand_y[4][2] = {
            {o_b, o_b - cur_t},            /* unten an oben */
            {o_t - cur->height, o_t - cur_b},/* oben an unten */
            {o_t, o_t - cur_t},            /* oben bündig */
            {o_b - cur->height, o_b - cur_b} /* unten bündig */
        };
        for (int k = 0; k < 4; k++) {
            int diff = cand_y[k][1];
            int adiff = diff < 0 ? -diff : diff;
            if (adiff <= snap_world && adiff < best_dy) {
                best_dy = adiff;
                target_y = cand_y[k][0];
            }
        }
    }

    cur->x = target_x;
    cur->y = target_y;
}

void layout_canvas_redraw(LayoutCanvas *c) {
    if (!c || !c->win) return;

    XSetForeground(c->dpy, c->gc, 0x2b2b2b); /* dunkler Window-Maker-Arbeitsbereich */
    XFillRectangle(c->dpy, c->win, c->gc, 0, 0, c->width, c->height);

    /* Feines Raster */
    XSetForeground(c->dpy, c->gc, 0x3a3a3a);
    for (int gx = 0; gx < c->width; gx += 20) {
        XDrawLine(c->dpy, c->win, c->gc, gx, 0, gx, c->height);
    }
    for (int gy = 0; gy < c->height; gy += 20) {
        XDrawLine(c->dpy, c->win, c->gc, 0, gy, c->width, gy);
    }

    for (int i = 0; i < c->box_count; i++) {
        const LayoutBox *b = &c->boxes[i];
        if (!b->enabled) continue;

        int rx, ry, rw, rh;
        box_to_rect(c, b, &rx, &ry, &rw, &rh);

        bool is_sel = (b->monitor_index == c->selected_index);
        XSetForeground(c->dpy, c->gc, is_sel ? 0x5c7cfa : 0x7a7a7a);
        XFillRectangle(c->dpy, c->win, c->gc, rx, ry, rw, rh);

        /* Bevel-Rahmen im NeXTSTEP-/Window-Maker-Stil */
        XSetForeground(c->dpy, c->gc, 0xe0e0e0);
        XDrawLine(c->dpy, c->win, c->gc, rx, ry, rx + rw - 1, ry);
        XDrawLine(c->dpy, c->win, c->gc, rx, ry, rx, ry + rh - 1);

        XSetForeground(c->dpy, c->gc, 0x111111);
        XDrawRectangle(c->dpy, c->win, c->gc, rx, ry, rw - 1, rh - 1);

        char label[96];
        snprintf(label, sizeof(label), "%s%s", b->primary ? "*" : "",
                 /* Name wird in main/Label ergänzt oder hier kurz gehalten */ "");
        (void)label;

        char res[64];
        snprintf(res, sizeof(res), "#%d %dx%d", b->monitor_index + 1, b->width, b->height);
        XSetForeground(c->dpy, c->gc, 0xffffff);
        XDrawString(c->dpy, c->win, c->gc, rx + 6, ry + 16, res, (int)strlen(res));
    }

    XFlush(c->dpy);
}

static void handle_x_event(XEvent *event, void *data) {
    LayoutCanvas *c = data;
    if (!c) return;

    if (event->type == Expose) {
        layout_canvas_redraw(c);
    } else if (event->type == ButtonPress && event->xbutton.button == Button1) {
        int mx = event->xbutton.x;
        int my = event->xbutton.y;
        for (int i = c->box_count - 1; i >= 0; i--) {
            const LayoutBox *b = &c->boxes[i];
            if (!b->enabled) continue;
            int rx, ry, rw, rh;
            box_to_rect(c, b, &rx, &ry, &rw, &rh);
            if (mx >= rx && mx <= rx + rw && my >= ry && my <= ry + rh) {
                c->dragging = true;
                c->drag_box = i;
                c->drag_offset_x = mx - rx;
                c->drag_offset_y = my - ry;
                c->selected_index = b->monitor_index;
                layout_canvas_redraw(c);
                if (c->on_change) {
                    c->on_change(b->monitor_index, b->x, b->y, c->userdata);
                }
                break;
            }
        }
    } else if (event->type == MotionNotify && c->dragging) {
        LayoutBox *b = &c->boxes[c->drag_box];
        int target_rx = event->xmotion.x - c->drag_offset_x;
        int target_ry = event->xmotion.y - c->drag_offset_y;
        b->x = (int)((target_rx - c->origin_x) / c->scale);
        b->y = (int)((target_ry - c->origin_y) / c->scale);
        snap_box(c, c->drag_box);
        layout_canvas_redraw(c);
        if (c->on_change) {
            c->on_change(b->monitor_index, b->x, b->y, c->userdata);
        }
    } else if (event->type == ButtonRelease && event->xbutton.button == Button1) {
        if (c->dragging) {
            snap_box(c, c->drag_box);
            c->dragging = false;
            layout_canvas_redraw(c);
            LayoutBox *b = &c->boxes[c->drag_box];
            if (c->on_change) {
                c->on_change(b->monitor_index, b->x, b->y, c->userdata);
            }
        }
    }
}

void layout_canvas_realize(LayoutCanvas *c) {
    if (!c || !c->frame || c->gc) return;

    WMRealizeWidget(c->frame);
    c->win = WMWidgetXID(c->frame);
    if (!c->win) return;

    XGCValues gcv;
    memset(&gcv, 0, sizeof(gcv));
    c->gc = XCreateGC(c->dpy, c->win, 0, &gcv);

    XSelectInput(c->dpy, c->win, ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask);
    WMCreateEventHandler(WMWidgetView(c->frame),
                         ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                         handle_x_event, c);
}


LayoutCanvas *layout_canvas_create(WMScreen *scr, WMWidget *parent, int x, int y, int w, int h) {
    LayoutCanvas *c = calloc(1, sizeof(*c));
    if (!c) return NULL;

    c->scr = scr;
    c->dpy = WMScreenDisplay(scr);
    c->width = w;
    c->height = h;
    c->scale = 0.1;

    c->frame = WMCreateFrame(parent);
    WMMoveWidget(c->frame, x, y);
    WMResizeWidget(c->frame, w, h);
    WMSetFrameRelief(c->frame, WRSunken);

    return c;
}

void layout_canvas_destroy(LayoutCanvas *c) {
    if (!c) return;
    if (c->gc && c->dpy) {
        XFreeGC(c->dpy, c->gc);
    }
    free(c);
}

void layout_canvas_set_layout(LayoutCanvas *c, const DisplayLayout *layout, int selected_index) {
    if (!c || !layout) return;
    c->box_count = 0;
    c->selected_index = selected_index;

    for (int i = 0; i < layout->count && c->box_count < MAX_BOXES; i++) {
        const MonitorInfo *m = &layout->monitors[i];
        if (!m->connected) continue;
        LayoutBox *b = &c->boxes[c->box_count++];
        b->monitor_index = i;
        b->x = m->x;
        b->y = m->y;
        b->width = m->width > 0 ? m->width : 1920;
        b->height = m->height > 0 ? m->height : 1080;
        b->enabled = m->enabled;
        b->primary = m->primary;
    }

    compute_transform(c);
    layout_canvas_redraw(c);
}

void layout_canvas_set_selected(LayoutCanvas *c, int selected_index) {
    if (!c) return;
    c->selected_index = selected_index;
    layout_canvas_redraw(c);
}

void layout_canvas_set_on_change(LayoutCanvas *c, LayoutChangedCallback cb, void *userdata) {
    if (!c) return;
    c->on_change = cb;
    c->userdata = userdata;
}