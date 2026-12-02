#include "../src/monitor.h"
#include <unistd.h>

static void test_monitor_sysinfo_and_sparkline(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    monitor_sysinfo_init(&state);
    monitor_sysinfo_poll(&state);

    g_assert_nonnull(state.cpu_model);
    g_assert_cmpint(state.cpu_cores, >=, 1);

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 480, 120);
    cairo_t *cr = cairo_create(surf);
    on_draw_monitor_surface(NULL, cr, 480, 120, NULL);
    on_draw_monitor_card(NULL, cr, 300, 100, NULL);
    draw_sparkline_graph(cr, 300, 80, state.cpu_hist, HISTORY_LEN, 100.0);
    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);

    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    monitor_sysinfo_cleanup(&state);
}

static void test_monitor_process_list_refresh(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 4;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);

    monitor_procs_refresh(&state);
    g_assert_nonnull(gtk_widget_get_first_child(state.proc_list_box));

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
}

static void test_column_headers_build(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.sort_col = PROC_SORT_CPU;
    state.sort_asc = FALSE;

    GtkWidget *hdr = build_proc_column_headers(&state);
    g_object_ref_sink(hdr);

    g_assert_nonnull(state.hdr_pid_btn);
    g_assert_nonnull(state.hdr_name_btn);
    g_assert_nonnull(state.hdr_state_btn);
    g_assert_nonnull(state.hdr_cpu_btn);
    g_assert_nonnull(state.hdr_mem_btn);
    g_assert_cmpint(state.col_pid_w, ==, 68);
    g_assert_cmpint(state.col_mem_w, ==, 96);
    g_assert_true(g_str_has_suffix(gtk_button_get_label(GTK_BUTTON(state.hdr_cpu_btn)), "▼"));

    g_object_unref(hdr);
}

static void test_column_sort_toggle(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.sort_col = PROC_SORT_CPU;
    state.sort_asc = FALSE;

    GtkWidget *hdr = build_proc_column_headers(&state);
    g_object_ref_sink(hdr);
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);

    g_signal_emit_by_name(state.hdr_name_btn, "clicked");
    g_assert_cmpint(state.sort_col, ==, PROC_SORT_NAME);
    g_assert_true(state.sort_asc);
    g_assert_true(g_str_has_suffix(gtk_button_get_label(GTK_BUTTON(state.hdr_name_btn)), "▲"));

    g_signal_emit_by_name(state.hdr_name_btn, "clicked");
    g_assert_false(state.sort_asc);
    g_assert_true(g_str_has_suffix(gtk_button_get_label(GTK_BUTTON(state.hdr_name_btn)), "▼"));

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
    g_object_unref(hdr);
}

static void test_column_sort_ordering(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);

    state.sort_col = PROC_SORT_PID;
    state.sort_asc = TRUE;
    monitor_procs_refresh(&state);
    GtkWidget *first_asc = gtk_widget_get_first_child(state.proc_list_box);
    g_assert_nonnull(first_asc);
    GtkWidget *pid_lbl_asc = g_object_get_data(G_OBJECT(first_asc), "col-pid-lbl");
    int pid_asc = atoi(gtk_label_get_text(GTK_LABEL(pid_lbl_asc)));

    state.sort_asc = FALSE;
    monitor_procs_refresh(&state);
    GtkWidget *first_desc = gtk_widget_get_first_child(state.proc_list_box);
    g_assert_nonnull(first_desc);
    GtkWidget *pid_lbl_desc = g_object_get_data(G_OBJECT(first_desc), "col-pid-lbl");
    int pid_desc = atoi(gtk_label_get_text(GTK_LABEL(pid_lbl_desc)));

    g_assert_cmpint(pid_desc, >, pid_asc);

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
}

static void test_column_resize_handles(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    GtkWidget *hdr = build_proc_column_headers(&state);
    g_object_ref_sink(hdr);
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);
    monitor_procs_refresh(&state);

    /* Find first resizer child and simulate a drag update */
    GtkWidget *resizer = NULL;
    for (GtkWidget *c = gtk_widget_get_first_child(hdr); c != NULL; c = gtk_widget_get_next_sibling(c))
    {
        if (gtk_widget_has_css_class(c, "list-col-resizer"))
        {
            resizer = c;
            break;
        }
    }
    g_assert_nonnull(resizer);

    GListModel *ctrls = gtk_widget_observe_controllers(resizer);
    GtkGestureDrag *drag = NULL;
    for (guint i = 0; i < g_list_model_get_n_items(ctrls); i++)
    {
        GObject *item = g_list_model_get_item(ctrls, i);
        if (GTK_IS_GESTURE_DRAG(item))
            drag = GTK_GESTURE_DRAG(item);
        g_object_unref(item);
    }
    g_object_unref(ctrls);
    g_assert_nonnull(drag);

    g_signal_emit_by_name(drag, "drag-begin", 0.0, 0.0);
    g_signal_emit_by_name(drag, "drag-update", 30.0, 0.0);
    g_assert_cmpint(state.col_pid_w, ==, 98);

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
    g_object_unref(hdr);
}

static void test_process_search_filter(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);
    state.proc_search = gtk_search_entry_new();
    g_object_ref_sink(state.proc_search);

    char *self_pid = g_strdup_printf("%d", (int)getpid());
    gtk_editable_set_text(GTK_EDITABLE(state.proc_search), self_pid);
    g_free(self_pid);
    monitor_procs_refresh(&state);
    g_assert_nonnull(gtk_widget_get_first_child(state.proc_list_box));

    gtk_editable_set_text(GTK_EDITABLE(state.proc_search), "__nonexistent_proc_xyz_999__");
    monitor_procs_refresh(&state);
    g_assert_null(gtk_widget_get_first_child(state.proc_list_box));

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_search);
    g_object_unref(state.proc_list_box);
}

static void test_process_count_label(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);
    state.proc_count_lbl = gtk_label_new("");
    g_object_ref_sink(state.proc_count_lbl);

    monitor_procs_refresh(&state);
    const char *txt = gtk_label_get_text(GTK_LABEL(state.proc_count_lbl));
    g_assert_nonnull(txt);
    g_assert_true(g_str_has_suffix(txt, "processes running"));
    g_assert_cmpint(atoi(txt), >, 0);

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_count_lbl);
    g_object_unref(state.proc_list_box);
}

static void test_context_menu_refresh_lock(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);

    state.context_menu_open = TRUE;
    monitor_procs_refresh(&state);
    g_assert_null(gtk_widget_get_first_child(state.proc_list_box));

    state.context_menu_open = FALSE;
    monitor_procs_refresh(&state);
    g_assert_nonnull(gtk_widget_get_first_child(state.proc_list_box));

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
}

static void test_row_click_highlights_and_opens_modal(void)
{
    MonitorState state;
    memset(&state, 0, sizeof(state));
    state.cpu_cores = 2;
    state.proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_ref_sink(state.proc_list_box);

    monitor_procs_refresh(&state);
    GtkWidget *first_row = gtk_widget_get_first_child(state.proc_list_box);
    g_assert_nonnull(first_row);

    g_signal_emit_by_name(first_row, "clicked");
    g_assert_true(gtk_widget_has_css_class(first_row, "active"));
    g_assert_cmpint(state.selected_pid, >, 0);
    g_assert_true(state.context_menu_open);

    /* Close the modal window opened by clicking the row */
    GList *toplevels = gtk_window_list_toplevels();
    for (GList *l = toplevels; l != NULL; l = l->next)
    {
        if (GTK_IS_WINDOW(l->data))
            gtk_window_destroy(GTK_WINDOW(l->data));
    }
    g_list_free(toplevels);

    monitor_procs_cleanup(&state);
    g_object_unref(state.proc_list_box);
}

static void test_sparkline_edge_cases(void)
{
    double samples[HISTORY_LEN];
    for (int i = 0; i < HISTORY_LEN; i++)
        samples[i] = (double)(i % 10) * 10.0;

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 90);
    cairo_t *cr = cairo_create(surf);

    /* Zero max_val fallback and tiny widget guard */
    draw_sparkline_graph(cr, 320, 90, samples, HISTORY_LEN, 0.0);
    draw_sparkline_graph(cr, 4, 4, samples, HISTORY_LEN, 100.0);
    on_draw_monitor_surface(NULL, cr, 0, 0, NULL);
    on_draw_monitor_card(NULL, cr, 1, 1, NULL);

    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
}

static gboolean ignore_portal_warning(const char *log_domain, GLogLevelFlags log_level, const char *message, gpointer user_data)
{
    (void)log_domain;
    (void)log_level;
    (void)user_data;
    if (message && strstr(message, "Cannot get portal"))
        return FALSE;
    return TRUE;
}

static void test_full_window_activation(void)
{
    g_test_log_set_fatal_handler(ignore_portal_warning, NULL);
    GtkApplication *app = gtk_application_new("org.blurred.monitor.test", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate_monitor), NULL);
    g_application_register(G_APPLICATION(app), NULL, NULL);
    g_application_activate(G_APPLICATION(app));

    MonitorState *state = g_object_get_data(G_OBJECT(app), "monitor-state");
    g_assert_nonnull(state);
    g_assert_nonnull(state->window);
    g_assert_nonnull(state->stack);

    g_signal_emit_by_name(state->nav_proc_btn, "clicked");
    g_assert_cmpstr(gtk_stack_get_visible_child_name(GTK_STACK(state->stack)), ==, "procs");

g_signal_emit_by_name(state->nav_perf_btn, "clicked");
g_assert_cmpstr(gtk_stack_get_visible_child_name(GTK_STACK(state->stack)), ==, "perf");
gtk_window_destroy(GTK_WINDOW(state->window));
g_object_unref(app);
}
int main(int argc, char **argv)
{
g_setenv("GSK_RENDERER", "cairo", FALSE);
g_setenv("GTK_A11Y", "none", FALSE);
    g_setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent", TRUE);
g_test_init(&argc, &argv, NULL);
gtk_init();
g_test_add_func("/monitor/sysinfo_and_sparkline", test_monitor_sysinfo_and_sparkline);
g_test_add_func("/monitor/process_list_refresh", test_monitor_process_list_refresh);
g_test_add_func("/monitor/column_headers_build", test_column_headers_build);
g_test_add_func("/monitor/column_sort_toggle", test_column_sort_toggle);
g_test_add_func("/monitor/column_sort_ordering", test_column_sort_ordering);
g_test_add_func("/monitor/column_resize_handles", test_column_resize_handles);
g_test_add_func("/monitor/process_search_filter", test_process_search_filter);
g_test_add_func("/monitor/process_count_label", test_process_count_label);
g_test_add_func("/monitor/context_menu_refresh_lock", test_context_menu_refresh_lock);
g_test_add_func("/monitor/row_click_highlights_and_opens_modal", test_row_click_highlights_and_opens_modal);
g_test_add_func("/monitor/sparkline_edge_cases", test_sparkline_edge_cases);
g_test_add_func("/monitor/full_window_activation", test_full_window_activation);
return g_test_run();
}
