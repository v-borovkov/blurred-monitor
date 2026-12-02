#include "monitor.h"
#include <signal.h>

static gboolean detect_resize_edge(GtkWidget *window, double x, double y, GdkSurfaceEdge *out_edge)
{
    int w = gtk_widget_get_width(window);
    int h = gtk_widget_get_height(window);
    const double margin = 20.0;

    if (gtk_window_is_maximized(GTK_WINDOW(window)))
        return FALSE;

    gboolean left = (x >= 0 && x <= margin);
    gboolean right = (x >= w - margin && x <= w);
    gboolean top = (y >= 0 && y <= margin);
    gboolean bottom = (y >= h - margin && y <= h);

    if (top && left)     { *out_edge = GDK_SURFACE_EDGE_NORTH_WEST; return TRUE; }
    if (top && right)    { *out_edge = GDK_SURFACE_EDGE_NORTH_EAST; return TRUE; }
    if (bottom && left)  { *out_edge = GDK_SURFACE_EDGE_SOUTH_WEST; return TRUE; }
    if (bottom && right) { *out_edge = GDK_SURFACE_EDGE_SOUTH_EAST; return TRUE; }
    if (left)            { *out_edge = GDK_SURFACE_EDGE_WEST; return TRUE; }
    if (right)           { *out_edge = GDK_SURFACE_EDGE_EAST; return TRUE; }
    if (top)             { *out_edge = GDK_SURFACE_EDGE_NORTH; return TRUE; }
    if (bottom)          { *out_edge = GDK_SURFACE_EDGE_SOUTH; return TRUE; }
    return FALSE;
}

static const char *cursor_name_for_edge(GdkSurfaceEdge edge)
{
    switch (edge)
    {
    case GDK_SURFACE_EDGE_NORTH_WEST: return "nw-resize";
    case GDK_SURFACE_EDGE_SOUTH_EAST: return "se-resize";
    case GDK_SURFACE_EDGE_NORTH_EAST: return "ne-resize";
    case GDK_SURFACE_EDGE_SOUTH_WEST: return "sw-resize";
    case GDK_SURFACE_EDGE_WEST:       return "w-resize";
    case GDK_SURFACE_EDGE_EAST:       return "e-resize";
    case GDK_SURFACE_EDGE_NORTH:      return "n-resize";
    case GDK_SURFACE_EDGE_SOUTH:      return "s-resize";
    default:                          return "default";
    }
}

static void on_window_pointer_motion(GtkEventControllerMotion *ctrl, double x, double y, gpointer user_data)
{
    (void)ctrl;
    GtkWidget *window = GTK_WIDGET(user_data);
    GdkSurfaceEdge edge;
    if (detect_resize_edge(window, x, y, &edge))
        gtk_widget_set_cursor_from_name(window, cursor_name_for_edge(edge));
    else
        gtk_widget_set_cursor_from_name(window, NULL);
}

static void on_window_border_pressed(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    (void)n_press;
    GtkWidget *window = GTK_WIDGET(user_data);
    GdkSurfaceEdge edge;
    if (detect_resize_edge(window, x, y, &edge))
    {
        GtkNative *native = gtk_widget_get_native(window);
        GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
        GdkEvent *event = gtk_gesture_get_last_event(GTK_GESTURE(gesture), NULL);
        if (GDK_IS_TOPLEVEL(surface) && event)
        {
            gdk_toplevel_begin_resize(GDK_TOPLEVEL(surface), edge,
                                      gdk_event_get_device(event), GDK_BUTTON_PRIMARY,
                                      x, y, gdk_event_get_time(event));
            gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        }
    }
}

static void on_draw_cpu_graph(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer user_data)
{
    (void)area;
    const MonitorState *state = (const MonitorState *)user_data;
    draw_sparkline_graph(cr, width, height, state->cpu_hist, HISTORY_LEN, 100.0);
}

static void on_draw_mem_graph(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer user_data)
{
    (void)area;
    const MonitorState *state = (const MonitorState *)user_data;
    draw_sparkline_graph(cr, width, height, state->mem_hist, HISTORY_LEN, 100.0);
}

static void on_draw_net_graph(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer user_data)
{
    (void)area;
    MonitorState *state = (MonitorState *)user_data;
    double peak = 64.0;
    for (int i = 0; i < HISTORY_LEN; i++)
    {
        double tot = state->net_rx_hist[i] + state->net_tx_hist[i];
        if (tot > peak)
            peak = tot;
    }
    double combined[HISTORY_LEN];
    for (int i = 0; i < HISTORY_LEN; i++)
        combined[i] = state->net_rx_hist[i] + state->net_tx_hist[i];
    draw_sparkline_graph(cr, width, height, combined, HISTORY_LEN, peak * 1.15);
}

static GtkWidget *wrap_in_card(GtkWidget *child)
{
    GtkWidget *ov = gtk_overlay_new();
    gtk_widget_set_hexpand(ov, TRUE);

    GtkWidget *bg = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_monitor_card, NULL, NULL);
    blurred_theme_register_canvas(bg);
    gtk_overlay_set_child(GTK_OVERLAY(ov), bg);

    gtk_widget_set_margin_start(child, 18);
    gtk_widget_set_margin_end(child, 18);
    gtk_widget_set_margin_top(child, 14);
    gtk_widget_set_margin_bottom(child, 14);
    gtk_overlay_add_overlay(GTK_OVERLAY(ov), child);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(ov), child, TRUE);
    return ov;
}

static GtkWidget *build_metric_card(const char *title,
                                    GtkWidget **out_val_lbl,
                                    GtkWidget **out_sub_lbl,
                                    GtkWidget **out_graph,
                                    GtkDrawingAreaDrawFunc draw_fn,
                                    MonitorState *state)
{
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *t = gtk_label_new(title);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_widget_set_hexpand(t, TRUE);
    gtk_widget_add_css_class(t, "monitor-card-title");

    GtkWidget *val = gtk_label_new("0.0%");
    gtk_widget_set_halign(val, GTK_ALIGN_END);
    gtk_widget_add_css_class(val, "monitor-card-val");

    gtk_box_append(GTK_BOX(hdr), t);
    gtk_box_append(GTK_BOX(hdr), val);
    gtk_box_append(GTK_BOX(vbox), hdr);

    GtkWidget *graph = gtk_drawing_area_new();
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(graph), 82);
    gtk_widget_set_hexpand(graph, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(graph), draw_fn, state, NULL);
    blurred_theme_register_canvas(graph);
    gtk_box_append(GTK_BOX(vbox), graph);

    GtkWidget *sub = gtk_label_new("");
    gtk_widget_set_halign(sub, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(sub, "monitor-card-sub");
    gtk_box_append(GTK_BOX(vbox), sub);

    *out_val_lbl = val;
    *out_sub_lbl = sub;
    *out_graph = graph;
    return wrap_in_card(vbox);
}

static GtkWidget *build_performance_page(MonitorState *state)
{
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_widget_add_css_class(scroll, "monitor-page-scroll");

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    gtk_box_append(GTK_BOX(box), build_metric_card(
        "CPU Utilization", &state->cpu_val_lbl, &state->cpu_sub_lbl, &state->cpu_graph, on_draw_cpu_graph, state));

    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(row2), TRUE);
    gtk_box_append(GTK_BOX(row2), build_metric_card(
        "Memory & Swap", &state->mem_val_lbl, &state->mem_sub_lbl, &state->mem_graph, on_draw_mem_graph, state));
    gtk_box_append(GTK_BOX(row2), build_metric_card(
        "Network Throughput", &state->net_val_lbl, &state->net_sub_lbl, &state->net_graph, on_draw_net_graph, state));
    gtk_box_append(GTK_BOX(box), row2);

    GtkWidget *sys_lbl = gtk_label_new("Reading hardware telemetry...");
    gtk_widget_set_halign(sys_lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(sys_lbl, "monitor-card-sub");
    state->sys_info_lbl = sys_lbl;
    gtk_box_append(GTK_BOX(box), wrap_in_card(sys_lbl));

    return scroll;
}

static void on_end_proc_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    MonitorState *state = (MonitorState *)user_data;
    if (state->selected_pid > 1)
    {
        kill((pid_t)state->selected_pid, SIGTERM);
        state->selected_pid = 0;
        g_free(state->selected_name);
        state->selected_name = NULL;
        if (state->end_proc_btn)
        {
            gtk_button_set_label(GTK_BUTTON(state->end_proc_btn), "End Process");
            gtk_widget_set_sensitive(state->end_proc_btn, FALSE);
        }
        monitor_procs_refresh(state);
    }
}

static void on_proc_search_changed(GtkSearchEntry *entry, gpointer user_data)
{
    MonitorState *state = (MonitorState *)user_data;
    const char *txt = gtk_editable_get_text(GTK_EDITABLE(entry));
    if (txt && *txt && state->stack &&
        g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(state->stack)), "procs") != 0)
    {
        gtk_stack_set_visible_child_name(GTK_STACK(state->stack), "procs");
        gtk_widget_add_css_class(state->nav_proc_btn, "active");
        gtk_widget_remove_css_class(state->nav_perf_btn, "active");
    }
    monitor_procs_refresh(state);
}

static GtkWidget *build_processes_page(MonitorState *state)
{
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_vexpand(vbox, TRUE);

    gtk_box_append(GTK_BOX(vbox), build_proc_column_headers(state));

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_widget_add_css_class(scroll, "monitor-page-scroll");

    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_box_append(GTK_BOX(vbox), scroll);
    state->proc_list_box = list;

    return vbox;
}

static gboolean on_monitor_tick(gpointer user_data)
{

MonitorState *state = (MonitorState *)user_data;
if (!state)
return G_SOURCE_REMOVE;
monitor_sysinfo_poll(state);
monitor_procs_refresh(state);
return G_SOURCE_CONTINUE;
}
static void on_tab_perf_clicked(GtkButton *btn, gpointer user_data)
{
(void)btn;
MonitorState *state = (MonitorState *)user_data;
gtk_stack_set_visible_child_name(GTK_STACK(state->stack), "perf");
gtk_widget_add_css_class(state->nav_perf_btn, "active");
gtk_widget_remove_css_class(state->nav_proc_btn, "active");
}
static void on_tab_proc_clicked(GtkButton *btn, gpointer user_data)
{
(void)btn;
MonitorState *state = (MonitorState *)user_data;
gtk_stack_set_visible_child_name(GTK_STACK(state->stack), "procs");
gtk_widget_add_css_class(state->nav_proc_btn, "active");
gtk_widget_remove_css_class(state->nav_perf_btn, "active");
}
static void on_min_clicked(GtkButton *btn, GtkWindow *win)
{
(void)btn;
gtk_window_minimize(win);
}
static void on_max_clicked(GtkButton *btn, GtkWindow *win)
{
(void)btn;
if (gtk_window_is_maximized(win))
gtk_window_unmaximize(win);
else
gtk_window_maximize(win);
}
static void on_close_clicked(GtkButton *btn, GtkWindow *win)
{
(void)btn;
gtk_window_close(win);
}
static void on_monitor_destroy(GtkWidget *w, gpointer user_data)
{
(void)w;
MonitorState *state = (MonitorState *)user_data;
if (!state)
return;
if (state->poll_timer_id > 0)
{
g_source_remove(state->poll_timer_id);
state->poll_timer_id = 0;
}
monitor_sysinfo_cleanup(state);
monitor_procs_cleanup(state);
}
static void load_monitor_css(void)
{
GtkCssProvider *provider = gtk_css_provider_new();
if (g_file_test("src/monitor.css", G_FILE_TEST_EXISTS))
gtk_css_provider_load_from_path(provider, "src/monitor.css");
else if (g_file_test(DATADIR "/monitor.css", G_FILE_TEST_EXISTS))
gtk_css_provider_load_from_path(provider, DATADIR "/monitor.css");
gtk_style_context_add_provider_for_display(
gdk_display_get_default(),
GTK_STYLE_PROVIDER(provider),
GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
g_object_unref(provider);
}
void activate_monitor(GtkApplication *app, gpointer user_data)
{
(void)user_data;
load_monitor_css();
MonitorState *state = g_new0(MonitorState, 1);
state->app = app;
state->sort_col = PROC_SORT_CPU;
state->sort_asc = FALSE;
state->col_pid_w = 68;
state->col_state_w = 56;
state->col_cpu_w = 78;
state->col_mem_w = 96;
g_object_set_data_full(G_OBJECT(app), "monitor-state", state, g_free);
monitor_sysinfo_init(state);
GtkWidget *win = gtk_application_window_new(app);
gtk_window_set_title(GTK_WINDOW(win), "Blurred System Monitor");
gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
gtk_window_set_default_size(GTK_WINDOW(win), 960, 660);
gtk_widget_set_size_request(win, 760, 520);
gtk_widget_add_css_class(win, "blurred-monitor-window");
state->window = win;
g_signal_connect(win, "destroy", G_CALLBACK(on_monitor_destroy), state);
GtkWidget *overlay = gtk_overlay_new();
gtk_window_set_child(GTK_WINDOW(win), overlay);
GtkEventController *motion_ctrl = gtk_event_controller_motion_new();
gtk_event_controller_set_propagation_phase(motion_ctrl, GTK_PHASE_CAPTURE);
g_signal_connect(motion_ctrl, "motion", G_CALLBACK(on_window_pointer_motion), win);
gtk_widget_add_controller(overlay, motion_ctrl);
GtkGesture *resize_click = gtk_gesture_click_new();
gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(resize_click), GDK_BUTTON_PRIMARY);
gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(resize_click), GTK_PHASE_CAPTURE);
g_signal_connect(resize_click, "pressed", G_CALLBACK(on_window_border_pressed), win);
gtk_widget_add_controller(overlay, GTK_EVENT_CONTROLLER(resize_click));
GtkWidget *bg = gtk_drawing_area_new();
gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_monitor_surface, NULL, NULL);
blurred_theme_register_canvas(bg);
gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);
GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
gtk_widget_add_css_class(root, "window-inner");
GtkWidget *wh = gtk_window_handle_new();
GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
gtk_widget_add_css_class(header, "squircle-header-content");
gtk_window_handle_set_child(GTK_WINDOW_HANDLE(wh), header);
GtkWidget *title = gtk_label_new("System Monitor");
gtk_widget_set_halign(title, GTK_ALIGN_START);
gtk_widget_set_valign(title, GTK_ALIGN_CENTER);
gtk_widget_add_css_class(title, "monitor-title");
GtkWidget *nav_group = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
gtk_widget_add_css_class(nav_group, "joined-btn-group");
gtk_widget_set_valign(nav_group, GTK_ALIGN_CENTER);
gtk_widget_set_margin_start(nav_group, 8);
GtkWidget *btn_perf = gtk_button_new_with_label("Performance");
gtk_widget_add_css_class(btn_perf, "view-btn");
gtk_widget_add_css_class(btn_perf, "active");
gtk_widget_set_size_request(btn_perf, 106, 30);
g_signal_connect(btn_perf, "clicked", G_CALLBACK(on_tab_perf_clicked), state);
state->nav_perf_btn = btn_perf;
GtkWidget *btn_proc = gtk_button_new_with_label("Processes");
gtk_widget_add_css_class(btn_proc, "view-btn");
gtk_widget_set_size_request(btn_proc, 96, 30);
g_signal_connect(btn_proc, "clicked", G_CALLBACK(on_tab_proc_clicked), state);
state->nav_proc_btn = btn_proc;
gtk_box_append(GTK_BOX(nav_group), btn_perf);
gtk_box_append(GTK_BOX(nav_group), btn_proc);
GtkWidget *search = gtk_search_entry_new();
gtk_widget_add_css_class(search, "header-search");
gtk_widget_set_hexpand(search, TRUE);
gtk_widget_set_size_request(search, 160, 30);
gtk_widget_set_valign(search, GTK_ALIGN_CENTER);
g_object_set(search, "placeholder-text", "Filter processes by name or PID...", NULL);
g_signal_connect(search, "search-changed", G_CALLBACK(on_proc_search_changed), state);
state->proc_search = search;
GtkWidget *end_btn = gtk_button_new_with_label("End Process");
gtk_widget_add_css_class(end_btn, "monitor-danger-btn");
gtk_widget_set_valign(end_btn, GTK_ALIGN_CENTER);
gtk_widget_set_sensitive(end_btn, FALSE);
g_signal_connect(end_btn, "clicked", G_CALLBACK(on_end_proc_clicked), state);
state->end_proc_btn = end_btn;
GtkWidget *win_ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
gtk_widget_add_css_class(win_ctrl, "monitor-win-ctrl");
gtk_widget_set_valign(win_ctrl, GTK_ALIGN_CENTER);
gtk_widget_set_margin_start(win_ctrl, 8);
GtkWidget *min_b = gtk_button_new_from_icon_name("window-minimize-symbolic");
GtkWidget *max_b = gtk_button_new_from_icon_name("window-maximize-symbolic");
GtkWidget *cls_b = gtk_button_new_from_icon_name("window-close-symbolic");
gtk_widget_add_css_class(min_b, "win-ctrl-btn");
gtk_widget_add_css_class(max_b, "win-ctrl-btn");
gtk_widget_add_css_class(cls_b, "win-ctrl-btn");
gtk_widget_set_size_request(min_b, 30, 30);
gtk_widget_set_size_request(max_b, 30, 30);
gtk_widget_set_size_request(cls_b, 30, 30);
g_signal_connect(min_b, "clicked", G_CALLBACK(on_min_clicked), win);
g_signal_connect(max_b, "clicked", G_CALLBACK(on_max_clicked), win);
g_signal_connect(cls_b, "clicked", G_CALLBACK(on_close_clicked), win);
gtk_box_append(GTK_BOX(win_ctrl), min_b);
gtk_box_append(GTK_BOX(win_ctrl), max_b);
gtk_box_append(GTK_BOX(win_ctrl), cls_b);
gtk_box_append(GTK_BOX(header), title);
gtk_box_append(GTK_BOX(header), nav_group);
gtk_box_append(GTK_BOX(header), search);
gtk_box_append(GTK_BOX(header), end_btn);
gtk_box_append(GTK_BOX(header), win_ctrl);
gtk_box_append(GTK_BOX(root), wh);
GtkWidget *stack = gtk_stack_new();
gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
gtk_widget_set_vexpand(stack, TRUE);
gtk_stack_add_named(GTK_STACK(stack), build_performance_page(state), "perf");
gtk_stack_add_named(GTK_STACK(stack), build_processes_page(state), "procs");
state->stack = stack;
gtk_box_append(GTK_BOX(root), stack);
GtkWidget *status_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
gtk_widget_add_css_class(status_bar, "bottom-status-bar");
gtk_widget_set_halign(status_bar, GTK_ALIGN_CENTER);
GtkWidget *cnt_lbl = gtk_label_new("0 processes running");
gtk_widget_add_css_class(cnt_lbl, "status-bar-label");
gtk_widget_set_halign(cnt_lbl, GTK_ALIGN_CENTER);
state->proc_count_lbl = cnt_lbl;
gtk_box_append(GTK_BOX(status_bar), cnt_lbl);
gtk_box_append(GTK_BOX(root), status_bar);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), root);
gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), root, TRUE);
monitor_sysinfo_poll(state);
monitor_procs_refresh(state);
state->poll_timer_id = g_timeout_add_seconds(1, on_monitor_tick, state);
gtk_window_present(GTK_WINDOW(win));
}
