#include "../src/monitor.h"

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

int main(int argc, char **argv)
{
    g_setenv("GSK_RENDERER", "cairo", FALSE);
    g_setenv("GTK_A11Y", "none", FALSE);

    g_test_init(&argc, &argv, NULL);
    gtk_init();

    g_test_add_func("/monitor/sysinfo_and_sparkline", test_monitor_sysinfo_and_sparkline);
    g_test_add_func("/monitor/process_list_refresh", test_monitor_process_list_refresh);

    return g_test_run();
}
