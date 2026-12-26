#include "xrandr_parser.h"

#include <WINGs/WINGs.h>
#include <X11/Xlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    DisplayLayout layout;
    WMList *monitor_list;
    WMLabel *detail_label;
    WMScreen *scr;
} AppState;

static void refresh_monitor_list(AppState *app) {
    xrandr_free_layout(&app->layout);
    WMClearList(app->monitor_list);

    if (xrandr_query_layout(&app->layout) != 0) {
        WMSetLabelText(app->detail_label, "Fehler: Konnte xrandr --query nicht auslesen.");
        return;
    }

    if (app->layout.count == 0) {
        WMSetLabelText(app->detail_label, "Keine Monitore gefunden.");
        return;
    }

    for (int i = 0; i < app->layout.count; i++) {
        const MonitorInfo *m = &app->layout.monitors[i];
        char entry[160];
        snprintf(entry, sizeof(entry), "%s  [%s]%s",
                 m->name,
                 m->connected ? "connected" : "disconnected",
                 m->primary ? " (primary)" : "");
        WMAddListItem(app->monitor_list, entry);
    }

    WMSelectListItem(app->monitor_list, 0);
}

static void on_monitor_selected(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    int row = WMGetListSelectedItemRow(app->monitor_list);
    if (row < 0 || row >= app->layout.count) {
        return;
    }

    const MonitorInfo *m = &app->layout.monitors[row];
    char info[512];
    if (!m->connected) {
        snprintf(info, sizeof(info),
                 "Monitor: %s\nStatus: getrennt\nModi: %d",
                 m->name, m->mode_count);
    } else if (!m->enabled) {
        snprintf(info, sizeof(info),
                 "Monitor: %s\nStatus: verbunden (deaktiviert)\nModi: %d",
                 m->name, m->mode_count);
    } else {
        snprintf(info, sizeof(info),
                 "Monitor: %s%s\nStatus: aktiv\nGeometrie: %dx%d+%d+%d\nModi: %d",
                 m->name,
                 m->primary ? " [primary]" : "",
                 m->width, m->height, m->x, m->y,
                 m->mode_count);
    }
    WMSetLabelText(app->detail_label, info);
}

static void on_refresh_clicked(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    refresh_monitor_list(app);
    on_monitor_selected(NULL, app);
}

static void on_close_window(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    xrandr_free_layout(&app->layout);
    WMBreakMainLoop(app->scr);
}

int main(int argc, char **argv) {
    WMInitializeApplication("WMDisplayConfigurator", &argc, argv);

    Display *dpy = XOpenDisplay("");
    if (!dpy) {
        fprintf(stderr, "Konnte X-Display nicht öffnen.\n");
        return 1;
    }

    AppState app;
    memset(&app, 0, sizeof(app));
    app.scr = WMCreateScreen(dpy, DefaultScreen(dpy));

    WMWindow *win = WMCreateWindow(app.scr, "mainWindow");
    WMSetWindowTitle(win, "wmdconfigurator");
    WMResizeWidget(win, 460, 260);
    WMSetWindowCloseAction(win, on_close_window, &app);

    WMLabel *header = WMCreateLabel(win);
    WMMoveWidget(header, 16, 14);
    WMResizeWidget(header, 428, 22);
    WMSetLabelText(header, "Erkannte Outputs (xrandr)");

    app.monitor_list = WMCreateList(win);
    WMMoveWidget(app.monitor_list, 16, 44);
    WMResizeWidget(app.monitor_list, 200, 160);
    WMSetListAction(app.monitor_list, on_monitor_selected, &app);

    app.detail_label = WMCreateLabel(win);
    WMMoveWidget(app.detail_label, 232, 44);
    WMResizeWidget(app.detail_label, 212, 160);
    WMSetLabelText(app.detail_label, "Lade Monitore...");

    WMButton *refresh_btn = WMCreateCommandButton(win);
    WMMoveWidget(refresh_btn, 16, 216);
    WMResizeWidget(refresh_btn, 110, 28);
    WMSetButtonText(refresh_btn, "Neu laden");
    WMSetButtonAction(refresh_btn, on_refresh_clicked, &app);

    WMRealizeWidget(win);
    WMMapSubwidgets(win);
    WMMapWidget(win);

    refresh_monitor_list(&app);
    on_monitor_selected(NULL, &app);

    WMScreenMainLoop(app.scr);

    xrandr_free_layout(&app.layout);
    return 0;
}