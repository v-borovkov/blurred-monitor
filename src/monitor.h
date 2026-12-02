#ifndef MONITOR_H
#define MONITOR_H

#include <gtk/gtk.h>
#include "blurred_theme.h"

#define HISTORY_LEN 60

typedef enum {
    PROC_SORT_PID = 0,
    PROC_SORT_NAME,
    PROC_SORT_STATE,
    PROC_SORT_CPU,
    PROC_SORT_MEM
} ProcSortCol;

typedef struct {
    int pid;
    char *name;
    char state;
    double cpu_pct;
    double mem_mb;
    guint64 utime_stime;
} ProcEntry;

typedef struct {
    GtkApplication *app;
    GtkWidget *window;
    GtkWidget *stack;
    GtkWidget *nav_perf_btn;
    GtkWidget *nav_proc_btn;

    /* Live Metrics History (60 samples @ 1s) */
    double cpu_hist[HISTORY_LEN];
    double mem_hist[HISTORY_LEN];
    double net_rx_hist[HISTORY_LEN];
    double net_tx_hist[HISTORY_LEN];

    /* CPU / Mem / Net raw counters */
    guint64 prev_cpu_total;
    guint64 prev_cpu_idle;
    double cur_cpu_pct;
    char *cpu_model;
    int cpu_cores;
    char *load_avg_str;

    double mem_used_gb;
    double mem_total_gb;
    double cur_mem_pct;
    double swap_used_gb;
    double swap_total_gb;

    guint64 prev_rx_bytes;
    guint64 prev_tx_bytes;
    double cur_rx_kbps;
    double cur_tx_kbps;

    /* Performance Widgets */
    GtkWidget *cpu_val_lbl;
    GtkWidget *cpu_sub_lbl;
    GtkWidget *cpu_graph;

    GtkWidget *mem_val_lbl;
    GtkWidget *mem_sub_lbl;
    GtkWidget *mem_graph;

    GtkWidget *net_val_lbl;
    GtkWidget *net_sub_lbl;
    GtkWidget *net_graph;

    GtkWidget *sys_info_lbl;

    /* Processes Tab & Sortable/Resizable Columns */
    GtkWidget *proc_search;
    GtkWidget *proc_list_box;
    GtkWidget *proc_count_lbl;
    GHashTable *prev_proc_ticks;
    guint64 prev_sys_ticks_delta;

    ProcSortCol sort_col;
    gboolean sort_asc;
    int col_pid_w;
    int col_state_w;
    int col_cpu_w;
    int col_mem_w;

    GtkWidget *hdr_pid_btn;
    GtkWidget *hdr_name_btn;
    GtkWidget *hdr_state_btn;
    GtkWidget *hdr_cpu_btn;
    GtkWidget *hdr_mem_btn;

    gboolean context_menu_open;
    int selected_pid;
    char *selected_name;
    GtkWidget *end_proc_btn;

    guint poll_timer_id;
} MonitorState;

/* monitor_squircle.c */
void on_draw_monitor_surface(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);
void on_draw_monitor_card(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);
void draw_sparkline_graph(cairo_t *cr, int width, int height, const double *samples, int count, double max_val);

/* monitor_sysinfo.c */
void monitor_sysinfo_init(MonitorState *state);
void monitor_sysinfo_poll(MonitorState *state);
void monitor_sysinfo_cleanup(MonitorState *state);

/* monitor_procs.c */
GtkWidget *build_proc_column_headers(MonitorState *state);
void monitor_procs_refresh(MonitorState *state);
void monitor_procs_cleanup(MonitorState *state);

/* monitor_ui.c */
void activate_monitor(GtkApplication *app, gpointer user_data);

#endif
