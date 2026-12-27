#include "layout_canvas.h"
#include "xrandr_apply.h"
#include "xrandr_parser.h"

#include <WINGs/WINGs.h>
#include <X11/Xlib.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    DisplayLayout layout;
    WMScreen *scr;
    LayoutCanvas *canvas;

    WMList *monitor_list;
    WMLabel *detail_label;
    WMLabel *status_label;

    WMButton *enabled_chk;
    WMButton *primary_chk;
    WMPopUpButton *mode_popup;
    WMTextField *rate_field;
    WMTextField *pos_x_field;
    WMTextField *pos_y_field;

    int selected_row;

    DisplayLayout initial_layout;
    bool has_initial_layout;

    DisplayApplyConfig rollback_cfg;
    bool rollback_pending;
    int rollback_seconds_left;
    WMHandlerID rollback_timer;

    WMWindow *rollback_win;
    WMLabel *rollback_label;
} AppState;

static void on_monitor_selected(WMWidget *w, void *data);
static void refresh_monitor_list(AppState *app, int preferred_row);

static void set_status(AppState *app, const char *msg) {
    if (app->status_label) {
        WMSetLabelText(app->status_label, msg);
    }
}

static bool mode_already_in_popup(WMPopUpButton *popup, const char *mode_name) {
    int count = WMGetPopUpButtonNumberOfItems(popup);
    for (int i = 0; i < count; i++) {
        char *item = WMGetPopUpButtonItem(popup, i);
        if (item && strcmp(item, mode_name) == 0) {
            return true;
        }
    }
    return false;
}

static void populate_controls_for_monitor(AppState *app, const MonitorInfo *m) {
    WMSetButtonSelected(app->enabled_chk, m->enabled ? 1 : 0);
    WMSetButtonSelected(app->primary_chk, m->primary ? 1 : 0);

    while (WMGetPopUpButtonNumberOfItems(app->mode_popup) > 0) {
        WMRemovePopUpButtonItem(app->mode_popup, 0);
    }

    int selected_idx = 0;
    for (int i = 0; i < m->mode_count; i++) {
        const DisplayMode *mode = &m->modes[i];
        if (mode->name[0] == '\0' || mode_already_in_popup(app->mode_popup, mode->name)) {
            continue;
        }
        WMAddPopUpButtonItem(app->mode_popup, mode->name);
        if (mode->is_current) {
            selected_idx = WMGetPopUpButtonNumberOfItems(app->mode_popup) - 1;
        }
    }

    if (WMGetPopUpButtonNumberOfItems(app->mode_popup) > 0) {
        WMSetPopUpButtonSelectedItem(app->mode_popup, selected_idx);
    }

    char buf[64];
    double rate = 0.0;
    for (int i = 0; i < m->mode_count; i++) {
        if (m->modes[i].is_current && m->modes[i].refresh_hz > 0.0) {
            rate = m->modes[i].refresh_hz;
            break;
        }
    }
    if (rate > 0.0) {
        snprintf(buf, sizeof(buf), "%.2f", rate);
    } else {
        buf[0] = '\0';
    }
    WMSetTextFieldText(app->rate_field, buf);

    snprintf(buf, sizeof(buf), "%d", m->x);
    WMSetTextFieldText(app->pos_x_field, buf);

    snprintf(buf, sizeof(buf), "%d", m->y);
    WMSetTextFieldText(app->pos_y_field, buf);
}

static void build_config_from_monitor(const MonitorInfo *m, DisplayApplyConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->output, sizeof(cfg->output), "%s", m->name);
    cfg->enabled = m->enabled;
    cfg->primary = m->primary;
    cfg->pos_x = m->x;
    cfg->pos_y = m->y;

    for (int i = 0; i < m->mode_count; i++) {
        if (m->modes[i].is_current) {
            snprintf(cfg->mode, sizeof(cfg->mode), "%s", m->modes[i].name);
            cfg->rate_hz = m->modes[i].refresh_hz;
            break;
        }
    }
}

static void close_rollback_dialog(AppState *app) {
    if (app->rollback_timer) {
        WMDeleteTimerHandler(app->rollback_timer);
        app->rollback_timer = NULL;
    }
    if (app->rollback_win) {
        WMUnmapWidget(app->rollback_win);
        WMDestroyWidget(app->rollback_win);
        app->rollback_win = NULL;
        app->rollback_label = NULL;
    }
    app->rollback_pending = false;
}

static void perform_rollback(AppState *app) {
    close_rollback_dialog(app);
    if (xrandr_apply_config(&app->rollback_cfg) == 0) {
        refresh_monitor_list(app, app->selected_row);
        set_status(app, "Status: Rollback ausgeführt.");
    } else {
        set_status(app, "Status: Rollback fehlgeschlagen.");
    }
}

static void on_rollback_keep(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    close_rollback_dialog(app);
    set_status(app, "Status: Änderungen beibehalten.");
}

static void on_rollback_revert(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    perform_rollback(app);
}

static void on_rollback_tick(void *data) {
    AppState *app = data;
    if (!app || !app->rollback_pending) {
        return;
    }

    app->rollback_timer = NULL;
    app->rollback_seconds_left--;
    if (app->rollback_seconds_left <= 0) {
        perform_rollback(app);
        return;
    }

    if (app->rollback_label) {
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "Änderungen beibehalten?\nAutomatischer Rollback in %ds.",
                 app->rollback_seconds_left);
        WMSetLabelText(app->rollback_label, msg);
    }

    app->rollback_timer = WMAddTimerHandler(1000, on_rollback_tick, app);
}

static void start_rollback_dialog(AppState *app, int seconds) {
    close_rollback_dialog(app);

    app->rollback_pending = true;
    app->rollback_seconds_left = seconds;

    app->rollback_win = WMCreateWindow(app->scr, "rollbackDialog");
    WMSetWindowTitle(app->rollback_win, "Anzeige bestätigen");
    WMResizeWidget(app->rollback_win, 340, 140);

    app->rollback_label = WMCreateLabel(app->rollback_win);
    WMMoveWidget(app->rollback_label, 16, 18);
    WMResizeWidget(app->rollback_label, 308, 56);

    char msg[160];
    snprintf(msg, sizeof(msg),
             "Änderungen beibehalten?\nAutomatischer Rollback in %ds.",
             app->rollback_seconds_left);
    WMSetLabelText(app->rollback_label, msg);

    WMButton *keep_btn = WMCreateCommandButton(app->rollback_win);
    WMMoveWidget(keep_btn, 16, 90);
    WMResizeWidget(keep_btn, 140, 30);
    WMSetButtonText(keep_btn, "Beibehalten");
    WMSetButtonAction(keep_btn, on_rollback_keep, app);

    WMButton *revert_btn = WMCreateCommandButton(app->rollback_win);
    WMMoveWidget(revert_btn, 184, 90);
    WMResizeWidget(revert_btn, 140, 30);
    WMSetButtonText(revert_btn, "Verwerfen");
    WMSetButtonAction(revert_btn, on_rollback_revert, app);

    WMRealizeWidget(app->rollback_win);
    WMMapSubwidgets(app->rollback_win);
    WMMapWidget(app->rollback_win);

    app->rollback_timer = WMAddTimerHandler(1000, on_rollback_tick, app);
}

static void on_canvas_monitor_changed(int monitor_index, int new_x, int new_y, void *userdata) {
    AppState *app = userdata;
    if (!app || monitor_index < 0 || monitor_index >= app->layout.count) {
        return;
    }

    app->layout.monitors[monitor_index].x = new_x;
    app->layout.monitors[monitor_index].y = new_y;

    if (app->selected_row != monitor_index) {
        app->selected_row = monitor_index;
        WMSelectListItem(app->monitor_list, monitor_index);
        on_monitor_selected(NULL, app);
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "%d", new_x);
    WMSetTextFieldText(app->pos_x_field, buf);

    snprintf(buf, sizeof(buf), "%d", new_y);
    WMSetTextFieldText(app->pos_y_field, buf);
}

static void on_monitor_selected(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    int row = WMGetListSelectedItemRow(app->monitor_list);
    if (row < 0 || row >= app->layout.count) {
        app->selected_row = -1;
        return;
    }
    app->selected_row = row;

    const MonitorInfo *m = &app->layout.monitors[row];
    char info[512];
    if (!m->connected) {
        snprintf(info, sizeof(info),
                 "Monitor: %s\nStatus: getrennt\nModi: %d",
                 m->name, m->mode_count);
    } else if (!m->enabled) {
        snprintf(info, sizeof(info),
                 "Monitor: %s\nStatus: verbunden (aus)\nModi: %d",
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
    populate_controls_for_monitor(app, m);

    if (app->canvas) {
        layout_canvas_set_selected(app->canvas, row);
    }
}

static void refresh_monitor_list(AppState *app, int preferred_row) {
    xrandr_free_layout(&app->layout);
    WMClearList(app->monitor_list);

    if (xrandr_query_layout(&app->layout) != 0) {
        WMSetLabelText(app->detail_label, "Fehler: Konnte xrandr --query nicht auslesen.");
        return;
    }

    if (!app->has_initial_layout && app->layout.count > 0) {
        app->initial_layout = app->layout;
        app->has_initial_layout = true;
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

    int row = (preferred_row >= 0 && preferred_row < app->layout.count) ? preferred_row : 0;
    WMSelectListItem(app->monitor_list, row);
    on_monitor_selected(NULL, app);

    if (app->canvas) {
        layout_canvas_set_layout(app->canvas, &app->layout, app->selected_row);
    }
}

static void on_refresh_clicked(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    refresh_monitor_list(app, app->selected_row);
    set_status(app, "Status: neu geladen.");
}

static void on_default_clicked(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    if (!app->has_initial_layout || app->selected_row < 0 || app->selected_row >= app->initial_layout.count) {
        set_status(app, "Status: kein Start-Snapshot verfügbar.");
        return;
    }

    const MonitorInfo *init_m = &app->initial_layout.monitors[app->selected_row];
    app->layout.monitors[app->selected_row] = *init_m;
    populate_controls_for_monitor(app, init_m);
    if (app->canvas) {
        layout_canvas_set_layout(app->canvas, &app->layout, app->selected_row);
    }
    set_status(app, "Status: Default geladen (noch nicht angewendet).");
}

static void on_apply_clicked(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    if (app->selected_row < 0 || app->selected_row >= app->layout.count) {
        set_status(app, "Status: kein Monitor ausgewählt.");
        return;
    }

    const MonitorInfo *m = &app->layout.monitors[app->selected_row];
    build_config_from_monitor(m, &app->rollback_cfg);

    DisplayApplyConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    snprintf(cfg.output, sizeof(cfg.output), "%s", m->name);
    cfg.enabled = (WMGetButtonSelected(app->enabled_chk) != 0);
    cfg.primary = (WMGetButtonSelected(app->primary_chk) != 0);

    int mode_idx = WMGetPopUpButtonSelectedItem(app->mode_popup);
    if (mode_idx >= 0) {
        char *mode_item = WMGetPopUpButtonItem(app->mode_popup, mode_idx);
        if (mode_item) {
            snprintf(cfg.mode, sizeof(cfg.mode), "%s", mode_item);
        }
    }

    char *rate_txt = WMGetTextFieldText(app->rate_field);
    if (rate_txt && rate_txt[0] != '\0') {
        cfg.rate_hz = atof(rate_txt);
    }
    if (rate_txt) {
        wfree(rate_txt);
    }

    char *x_txt = WMGetTextFieldText(app->pos_x_field);
    char *y_txt = WMGetTextFieldText(app->pos_y_field);
    cfg.pos_x = x_txt ? atoi(x_txt) : 0;
    cfg.pos_y = y_txt ? atoi(y_txt) : 0;
    if (x_txt) {
        wfree(x_txt);
    }
    if (y_txt) {
        wfree(y_txt);
    }

    if (xrandr_apply_config(&cfg) == 0) {
        refresh_monitor_list(app, app->selected_row);
        set_status(app, "Status: angewendet – bitte bestätigen.");
        start_rollback_dialog(app, 12);
    } else {
        set_status(app, "Status: xrandr fehlgeschlagen (Mode/Rate/Pos prüfen).");
    }
}

static void on_close_window(WMWidget *w, void *data) {
    (void)w;
    AppState *app = data;
    close_rollback_dialog(app);
    if (app->canvas) {
        layout_canvas_destroy(app->canvas);
        app->canvas = NULL;
    }
    xrandr_free_layout(&app->layout);
    exit(0);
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
    app.selected_row = -1;
    app.scr = WMCreateScreen(dpy, DefaultScreen(dpy));

    WMWindow *win = WMCreateWindow(app.scr, "mainWindow");
    WMSetWindowTitle(win, "wmdconfigurator");
    WMResizeWidget(win, 580, 490);
    WMSetWindowCloseAction(win, on_close_window, &app);

    WMLabel *header = WMCreateLabel(win);
    WMMoveWidget(header, 16, 12);
    WMResizeWidget(header, 220, 22);
    WMSetLabelText(header, "Outputs");

    app.monitor_list = WMCreateList(win);
    WMMoveWidget(app.monitor_list, 16, 38);
    WMResizeWidget(app.monitor_list, 220, 220);
    WMSetListAction(app.monitor_list, on_monitor_selected, &app);

    app.detail_label = WMCreateLabel(win);
    WMMoveWidget(app.detail_label, 252, 38);
    WMResizeWidget(app.detail_label, 312, 92);
    WMSetLabelText(app.detail_label, "Lade Monitore...");

    app.enabled_chk = WMCreateSwitchButton(win);
    WMMoveWidget(app.enabled_chk, 252, 138);
    WMResizeWidget(app.enabled_chk, 110, 24);
    WMSetButtonText(app.enabled_chk, "Aktiv");

    app.primary_chk = WMCreateSwitchButton(win);
    WMMoveWidget(app.primary_chk, 376, 138);
    WMResizeWidget(app.primary_chk, 130, 24);
    WMSetButtonText(app.primary_chk, "Primär");

    WMLabel *mode_lbl = WMCreateLabel(win);
    WMMoveWidget(mode_lbl, 252, 172);
    WMResizeWidget(mode_lbl, 80, 22);
    WMSetLabelText(mode_lbl, "Auflösung:");

    app.mode_popup = WMCreatePopUpButton(win);
    WMMoveWidget(app.mode_popup, 336, 170);
    WMResizeWidget(app.mode_popup, 160, 26);

    WMLabel *rate_lbl = WMCreateLabel(win);
    WMMoveWidget(rate_lbl, 252, 206);
    WMResizeWidget(rate_lbl, 80, 22);
    WMSetLabelText(rate_lbl, "Rate (Hz):");

    app.rate_field = WMCreateTextField(win);
    WMMoveWidget(app.rate_field, 336, 204);
    WMResizeWidget(app.rate_field, 90, 24);

    WMLabel *pos_lbl = WMCreateLabel(win);
    WMMoveWidget(pos_lbl, 252, 238);
    WMResizeWidget(pos_lbl, 80, 22);
    WMSetLabelText(pos_lbl, "Pos X / Y:");

    app.pos_x_field = WMCreateTextField(win);
    WMMoveWidget(app.pos_x_field, 336, 236);
    WMResizeWidget(app.pos_x_field, 72, 24);

    app.pos_y_field = WMCreateTextField(win);
    WMMoveWidget(app.pos_y_field, 416, 236);
    WMResizeWidget(app.pos_y_field, 72, 24);

    WMButton *refresh_btn = WMCreateCommandButton(win);
    WMMoveWidget(refresh_btn, 16, 274);
    WMResizeWidget(refresh_btn, 110, 28);
    WMSetButtonText(refresh_btn, "Neu laden");
    WMSetButtonAction(refresh_btn, on_refresh_clicked, &app);

    WMButton *default_btn = WMCreateCommandButton(win);
    WMMoveWidget(default_btn, 136, 274);
    WMResizeWidget(default_btn, 100, 28);
    WMSetButtonText(default_btn, "Default");
    WMSetButtonAction(default_btn, on_default_clicked, &app);

    WMButton *apply_btn = WMCreateCommandButton(win);
    WMMoveWidget(apply_btn, 454, 274);
    WMResizeWidget(apply_btn, 110, 28);
    WMSetButtonText(apply_btn, "Anwenden");
    WMSetButtonAction(apply_btn, on_apply_clicked, &app);

    app.status_label = WMCreateLabel(win);
    WMMoveWidget(app.status_label, 16, 454);
    WMResizeWidget(app.status_label, 548, 24);
    WMSetLabelText(app.status_label, "Status: bereit.");

    app.canvas = layout_canvas_create(app.scr, win, 16, 316, 548, 128);
    layout_canvas_set_on_change(app.canvas, on_canvas_monitor_changed, &app);

    WMRealizeWidget(win);
    layout_canvas_realize(app.canvas);
    WMMapSubwidgets(win);
    WMMapWidget(win);

    refresh_monitor_list(&app, 0);

    WMScreenMainLoop(app.scr);

    close_rollback_dialog(&app);
    if (app.canvas) {
        layout_canvas_destroy(app.canvas);
        app.canvas = NULL;
    }
    xrandr_free_layout(&app.layout);
    return 0;
}