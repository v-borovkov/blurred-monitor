#include "monitor.h"
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    MonitorState *state;
    int pid;
    char *name;
    GtkWidget *row_btn;
} ProcRowCtx;

typedef struct {
    MonitorState *state;
    ProcSortCol col;
    int start_w;
} ColResizeCtx;

static void free_proc_entry(gpointer p)
{
    ProcEntry *e = (ProcEntry *)p;
    if (!e)
        return;
    g_free(e->name);
    g_free(e);
}

static void free_row_ctx(gpointer p)
{
    ProcRowCtx *ctx = (ProcRowCtx *)p;
    if (!ctx)
        return;
    g_free(ctx->name);
    g_free(ctx);
}

static gint cmp_proc_dynamic(gconstpointer a, gconstpointer b, gpointer user_data)
{
    const MonitorState *state = (const MonitorState *)user_data;
    const ProcEntry *pa = *(const ProcEntry *const *)a;
    const ProcEntry *pb = *(const ProcEntry *const *)b;

    int res = 0;
    switch (state->sort_col)
    {
    case PROC_SORT_PID:
        res = (pa->pid > pb->pid) - (pa->pid < pb->pid);
        break;
    case PROC_SORT_NAME:
        res = g_ascii_strcasecmp(pa->name ? pa->name : "", pb->name ? pb->name : "");
        break;
    case PROC_SORT_STATE:
        res = (pa->state > pb->state) - (pa->state < pb->state);
        break;
    case PROC_SORT_MEM:
        res = (pa->mem_mb > pb->mem_mb) - (pa->mem_mb < pb->mem_mb);
        break;
    case PROC_SORT_CPU:
    default:
        res = (pa->cpu_pct > pb->cpu_pct) - (pa->cpu_pct < pb->cpu_pct);
        if (res == 0)
            res = (pa->mem_mb > pb->mem_mb) - (pa->mem_mb < pb->mem_mb);
        break;
    }

    if (res == 0)
        res = (pa->pid > pb->pid) - (pa->pid < pb->pid);

    return state->sort_asc ? res : -res;
}

static void update_column_header_labels(MonitorState *state)
{
    if (!state)
        return;
    const char *arrow = state->sort_asc ? " ▲" : " ▼";

    struct {
        GtkWidget *btn;
        ProcSortCol col;
        const char *base;
    } cols[] = {
        {state->hdr_pid_btn, PROC_SORT_PID, "PID"},
        {state->hdr_name_btn, PROC_SORT_NAME, "Process Name"},
        {state->hdr_state_btn, PROC_SORT_STATE, "State"},
        {state->hdr_cpu_btn, PROC_SORT_CPU, "CPU"},
        {state->hdr_mem_btn, PROC_SORT_MEM, "Memory"},
    };

    for (size_t i = 0; i < G_N_ELEMENTS(cols); i++)
    {
        if (!cols[i].btn)
            continue;
        char *txt = (state->sort_col == cols[i].col)
                        ? g_strdup_printf("%s%s", cols[i].base, arrow)
                        : g_strdup(cols[i].base);
        gtk_button_set_label(GTK_BUTTON(cols[i].btn), txt);
        g_free(txt);
    }
}

static void on_col_header_clicked(GtkButton *btn, gpointer user_data)
{
    MonitorState *state = (MonitorState *)user_data;
    ProcSortCol col = (ProcSortCol)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "sort-col"));

    if (state->sort_col == col)
    {
        state->sort_asc = !state->sort_asc;
    }
    else
    {
        state->sort_col = col;
        state->sort_asc = (col == PROC_SORT_NAME || col == PROC_SORT_PID || col == PROC_SORT_STATE);
    }
    update_column_header_labels(state);
    monitor_procs_refresh(state);
}

static void apply_column_widths_to_rows(MonitorState *state)
{
    if (!state || !state->proc_list_box)
        return;

    if (state->hdr_pid_btn)
        gtk_widget_set_size_request(state->hdr_pid_btn, state->col_pid_w, -1);
    if (state->hdr_state_btn)
        gtk_widget_set_size_request(state->hdr_state_btn, state->col_state_w, -1);
    if (state->hdr_cpu_btn)
        gtk_widget_set_size_request(state->hdr_cpu_btn, state->col_cpu_w, -1);
    if (state->hdr_mem_btn)
        gtk_widget_set_size_request(state->hdr_mem_btn, state->col_mem_w, -1);

    for (GtkWidget *row = gtk_widget_get_first_child(state->proc_list_box);
         row != NULL;
         row = gtk_widget_get_next_sibling(row))
    {
        GtkWidget *l_pid = g_object_get_data(G_OBJECT(row), "col-pid-lbl");
        GtkWidget *l_st  = g_object_get_data(G_OBJECT(row), "col-state-lbl");
        GtkWidget *l_cpu = g_object_get_data(G_OBJECT(row), "col-cpu-lbl");
        GtkWidget *l_mem = g_object_get_data(G_OBJECT(row), "col-mem-lbl");

        if (l_pid) gtk_widget_set_size_request(l_pid, state->col_pid_w, -1);
        if (l_st)  gtk_widget_set_size_request(l_st, state->col_state_w, -1);
        if (l_cpu) gtk_widget_set_size_request(l_cpu, state->col_cpu_w, -1);
        if (l_mem) gtk_widget_set_size_request(l_mem, state->col_mem_w, -1);
    }
}

static void on_resizer_drag_begin(GtkGestureDrag *gesture, double x, double y, gpointer user_data)
{
    (void)gesture;
    (void)x;
    (void)y;
    ColResizeCtx *rc = (ColResizeCtx *)user_data;
    switch (rc->col)
    {
    case PROC_SORT_PID:   rc->start_w = rc->state->col_pid_w; break;
    case PROC_SORT_STATE: rc->start_w = rc->state->col_state_w; break;
    case PROC_SORT_CPU:   rc->start_w = rc->state->col_cpu_w; break;
    case PROC_SORT_MEM:   rc->start_w = rc->state->col_mem_w; break;
    default: break;
    }
}

static void on_resizer_drag_update(GtkGestureDrag *gesture, double offset_x, double offset_y, gpointer user_data)
{
    (void)gesture;
    (void)offset_y;
    ColResizeCtx *rc = (ColResizeCtx *)user_data;
    int dx = (int)offset_x;

    switch (rc->col)
    {
    case PROC_SORT_PID:
        rc->state->col_pid_w = CLAMP(rc->start_w + dx, 48, 160);
        break;
    case PROC_SORT_STATE:
        rc->state->col_state_w = CLAMP(rc->start_w - dx, 44, 140);
        break;
    case PROC_SORT_CPU:
        rc->state->col_cpu_w = CLAMP(rc->start_w - dx, 56, 180);
        break;
    case PROC_SORT_MEM:
        rc->state->col_mem_w = CLAMP(rc->start_w - dx, 68, 220);
        break;
    default:
        break;
    }
    apply_column_widths_to_rows(rc->state);
}

static GtkWidget *make_col_resizer(MonitorState *state, ProcSortCol col)
{
    GtkWidget *handle = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(handle, "list-col-resizer");
    gtk_widget_set_cursor_from_name(handle, "col-resize");
    gtk_widget_set_halign(handle, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(handle, GTK_ALIGN_CENTER);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(bar, "list-col-resizer-bar");
    gtk_widget_set_halign(bar, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(bar, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(handle), bar);

    ColResizeCtx *rc = g_new0(ColResizeCtx, 1);
    rc->state = state;
    rc->col = col;

    GtkGesture *drag = gtk_gesture_drag_new();
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_resizer_drag_begin), rc);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_resizer_drag_update), rc);
    g_object_set_data_full(G_OBJECT(handle), "resize-ctx", rc, g_free);
    gtk_widget_add_controller(handle, GTK_EVENT_CONTROLLER(drag));

    return handle;
}

static GtkWidget *make_col_header_btn(MonitorState *state, ProcSortCol col, int width, gboolean hexpand, float xalign)
{
    GtkWidget *btn = gtk_button_new_with_label("");
    gtk_widget_add_css_class(btn, "list-col-btn");
    if (width > 0)
        gtk_widget_set_size_request(btn, width, -1);
    gtk_widget_set_hexpand(btn, hexpand);
    g_object_set_data(G_OBJECT(btn), "sort-col", GINT_TO_POINTER(col));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_col_header_clicked), state);

    GtkWidget *child = gtk_button_get_child(GTK_BUTTON(btn));
    if (child && GTK_IS_LABEL(child))
        gtk_label_set_xalign(GTK_LABEL(child), xalign);

    return btn;
}

GtkWidget *build_proc_column_headers(MonitorState *state)
{
    if (state->col_pid_w <= 0) state->col_pid_w = 68;
    if (state->col_state_w <= 0) state->col_state_w = 56;
    if (state->col_cpu_w <= 0) state->col_cpu_w = 78;
    if (state->col_mem_w <= 0) state->col_mem_w = 96;

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(hdr, "list-column-headers");

    state->hdr_pid_btn   = make_col_header_btn(state, PROC_SORT_PID, state->col_pid_w, FALSE, 0.0f);
    state->hdr_name_btn  = make_col_header_btn(state, PROC_SORT_NAME, -1, TRUE, 0.0f);
    state->hdr_state_btn = make_col_header_btn(state, PROC_SORT_STATE, state->col_state_w, FALSE, 0.5f);
    state->hdr_cpu_btn   = make_col_header_btn(state, PROC_SORT_CPU, state->col_cpu_w, FALSE, 1.0f);
    state->hdr_mem_btn   = make_col_header_btn(state, PROC_SORT_MEM, state->col_mem_w, FALSE, 1.0f);

    gtk_box_append(GTK_BOX(hdr), state->hdr_pid_btn);
    gtk_box_append(GTK_BOX(hdr), make_col_resizer(state, PROC_SORT_PID));
    gtk_box_append(GTK_BOX(hdr), state->hdr_name_btn);
    gtk_box_append(GTK_BOX(hdr), make_col_resizer(state, PROC_SORT_STATE));
    gtk_box_append(GTK_BOX(hdr), state->hdr_state_btn);
    gtk_box_append(GTK_BOX(hdr), make_col_resizer(state, PROC_SORT_CPU));
    gtk_box_append(GTK_BOX(hdr), state->hdr_cpu_btn);
    gtk_box_append(GTK_BOX(hdr), make_col_resizer(state, PROC_SORT_MEM));
    gtk_box_append(GTK_BOX(hdr), state->hdr_mem_btn);

    update_column_header_labels(state);
    return hdr;
}

static void close_proc_modal(GtkWidget *btn, MonitorState *state)
{
    GtkWidget *dlg = gtk_widget_get_ancestor(btn, GTK_TYPE_WINDOW);
    if (state)
        state->context_menu_open = FALSE;
    if (dlg && GTK_IS_WINDOW(dlg))
        gtk_window_close(GTK_WINDOW(dlg));
}

static gboolean on_proc_modal_close_req(GtkWindow *win, gpointer user_data)
{
    (void)win;
    MonitorState *state = (MonitorState *)user_data;
    if (state)
        state->context_menu_open = FALSE;
    return FALSE;
}

static gboolean on_proc_modal_key(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType mods, gpointer user_data)
{
    (void)ctrl;
    (void)keycode;
    (void)mods;
    if (keyval == GDK_KEY_Escape)
    {
        gtk_window_close(GTK_WINDOW(user_data));
        return TRUE;
    }
    return FALSE;
}

static void on_modal_sigterm_clicked(GtkButton *btn, gpointer user_data)
{
    ProcRowCtx *ctx = (ProcRowCtx *)user_data;
    MonitorState *state = ctx->state;
    int pid = ctx->pid;
    close_proc_modal(GTK_WIDGET(btn), state);
    if (pid > 1)
    {
        kill((pid_t)pid, SIGTERM);
        monitor_procs_refresh(state);
    }
}

static void on_modal_sigkill_clicked(GtkButton *btn, gpointer user_data)
{
    ProcRowCtx *ctx = (ProcRowCtx *)user_data;
    MonitorState *state = ctx->state;
    int pid = ctx->pid;
    close_proc_modal(GTK_WIDGET(btn), state);
    if (pid > 1)
    {
        kill((pid_t)pid, SIGKILL);
        monitor_procs_refresh(state);
    }
}

static void on_modal_killall_clicked(GtkButton *btn, gpointer user_data)
{
    ProcRowCtx *ctx = (ProcRowCtx *)user_data;
    MonitorState *state = ctx->state;
    char *pname = g_strdup(ctx->name);
    close_proc_modal(GTK_WIDGET(btn), state);
    if (pname && *pname)
    {
        const char *argv[] = {"killall", "-9", pname, NULL};
        g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
        monitor_procs_refresh(state);
    }
    g_free(pname);
}

static void on_modal_cancel_clicked(GtkButton *btn, gpointer user_data)
{
    close_proc_modal(GTK_WIDGET(btn), (MonitorState *)user_data);
}

static void on_proc_row_clicked(GtkButton *btn, gpointer user_data)
{
    ProcRowCtx *ctx = (ProcRowCtx *)user_data;
    MonitorState *state = ctx->state;

    state->selected_pid = ctx->pid;
    g_free(state->selected_name);
    state->selected_name = g_strdup(ctx->name);
    state->context_menu_open = TRUE;

    for (GtkWidget *w = gtk_widget_get_first_child(state->proc_list_box);
         w != NULL;
         w = gtk_widget_get_next_sibling(w))
    {
        if (w == GTK_WIDGET(btn))
            gtk_widget_add_css_class(w, "active");
        else
            gtk_widget_remove_css_class(w, "active");
    }

    if (state->end_proc_btn && ctx->pid > 1)
    {
        char *elbl = g_strdup_printf("End (%d)", ctx->pid);
        gtk_button_set_label(GTK_BUTTON(state->end_proc_btn), elbl);
        gtk_widget_set_sensitive(state->end_proc_btn, TRUE);
        g_free(elbl);
    }

    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Manage Process");
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_decorated(GTK_WINDOW(dlg), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 360, -1);
    if (state->window && GTK_IS_WINDOW(state->window))
        gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(state->window));
    gtk_widget_add_css_class(dlg, "monitor-modal-window");
    g_signal_connect(dlg, "close-request", G_CALLBACK(on_proc_modal_close_req), state);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_proc_modal_key), dlg);
    gtk_widget_add_controller(dlg, key_ctrl);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "monitor-modal-box");

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    char *title_txt = g_strdup_printf("%s  (PID %d)", ctx->name ? ctx->name : "Process", ctx->pid);
    GtkWidget *title_lbl = gtk_label_new(title_txt);
    gtk_widget_set_halign(title_lbl, GTK_ALIGN_START);
    gtk_widget_set_hexpand(title_lbl, TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(title_lbl, "monitor-title");
    g_free(title_txt);

    GtkWidget *x_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(x_btn, "win-ctrl-btn");
    gtk_widget_set_size_request(x_btn, 28, 28);
    g_signal_connect(x_btn, "clicked", G_CALLBACK(on_modal_cancel_clicked), state);

    gtk_box_append(GTK_BOX(hdr), title_lbl);
    gtk_box_append(GTK_BOX(hdr), x_btn);
    gtk_box_append(GTK_BOX(box), hdr);

    GtkWidget *sub_lbl = gtk_label_new("Choose how to stop this process:");
    gtk_widget_set_halign(sub_lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(sub_lbl, "monitor-card-sub");
    gtk_box_append(GTK_BOX(box), sub_lbl);

    char *term_lbl = g_strdup_printf("End Process — SIGTERM (PID %d)", ctx->pid);
    GtkWidget *b_term = gtk_button_new_with_label(term_lbl);
    gtk_widget_add_css_class(b_term, "monitor-modal-btn");
    g_signal_connect(b_term, "clicked", G_CALLBACK(on_modal_sigterm_clicked), ctx);
    gtk_box_append(GTK_BOX(box), b_term);
    g_free(term_lbl);

    char *kill_lbl = g_strdup_printf("Force Kill — SIGKILL / kill -9 (PID %d)", ctx->pid);
    GtkWidget *b_kill = gtk_button_new_with_label(kill_lbl);
    gtk_widget_add_css_class(b_kill, "monitor-danger-btn");
    g_signal_connect(b_kill, "clicked", G_CALLBACK(on_modal_sigkill_clicked), ctx);
    gtk_box_append(GTK_BOX(box), b_kill);
    g_free(kill_lbl);

    char *all_lbl = g_strdup_printf("Kill All \"%s\" Processes", ctx->name ? ctx->name : "process");
    GtkWidget *b_all = gtk_button_new_with_label(all_lbl);
    gtk_widget_add_css_class(b_all, "monitor-danger-btn");
    g_signal_connect(b_all, "clicked", G_CALLBACK(on_modal_killall_clicked), ctx);
    gtk_box_append(GTK_BOX(box), b_all);
    g_free(all_lbl);

    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_present(GTK_WINDOW(dlg));
}

static const char *format_proc_state(char st)
{
switch (st)
{
case 'R': return "Run";
case 'S': return "Sleep";
case 'D': return "Disk";
case 'Z': return "Zombie";
case 'T': return "Stop";
case 'I': return "Idle";
default:  return "Sleep";
}
}
void monitor_procs_refresh(MonitorState *state)
{
if (!state || !state->proc_list_box || state->context_menu_open)
        return;
if (!state->prev_proc_ticks)
state->prev_proc_ticks = g_hash_table_new(g_direct_hash, g_direct_equal);
GDir *dir = g_dir_open("/proc", 0, NULL);
if (!dir)
return;
const char *filter_raw = state->proc_search ? gtk_editable_get_text(GTK_EDITABLE(state->proc_search)) : "";
char *filter_lc = (filter_raw && *filter_raw) ? g_ascii_strdown(filter_raw, -1) : NULL;
long page_kb = sysconf(_SC_PAGESIZE) / 1024;
if (page_kb <= 0)
page_kb = 4;
int n_cpus = MAX(1, state->cpu_cores);
GPtrArray *list = g_ptr_array_new_with_free_func(free_proc_entry);
GHashTable *next_ticks = g_hash_table_new(g_direct_hash, g_direct_equal);
const char *dname = NULL;
int total_procs = 0;
while ((dname = g_dir_read_name(dir)) != NULL)
{
if (!isdigit((unsigned char)dname[0]))
continue;
int pid = atoi(dname);
if (pid <= 0)
continue;
total_procs++;
char *stat_path = g_strdup_printf("/proc/%d/stat", pid);
char *stat_buf = NULL;
if (!g_file_get_contents(stat_path, &stat_buf, NULL, NULL))
{
g_free(stat_path);
continue;
}
g_free(stat_path);
char *lparen = strchr(stat_buf, '(');
const char *rparen = strrchr(stat_buf, ')');
if (!lparen || !rparen || rparen <= lparen)
{
g_free(stat_buf);
continue;
}
char *comm = g_strndup(lparen + 1, (gsize)(rparen - lparen - 1));
char pstate = 'S';
guint64 utime = 0, stime = 0;
long rss_pages = 0;
if (sscanf(rparen + 2,
"%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
&pstate, &utime, &stime, &rss_pages) >= 3)
{
guint64 ticks = utime + stime;
g_hash_table_insert(next_ticks, GINT_TO_POINTER(pid), GUINT_TO_POINTER((guint)ticks));
double cpu_pct = 0.0;
gpointer prev_ptr = NULL;
if (state->prev_sys_ticks_delta > 0 &&
g_hash_table_lookup_extended(state->prev_proc_ticks, GINT_TO_POINTER(pid), NULL, &prev_ptr))
{
guint prev_t = GPOINTER_TO_UINT(prev_ptr);
if ((guint)ticks >= prev_t)
{
double d_ticks = (double)((guint)ticks - prev_t);
cpu_pct = CLAMP(100.0 * (d_ticks / (double)state->prev_sys_ticks_delta) * (double)n_cpus,
0.0, 100.0 * n_cpus);
}
}
gboolean match = TRUE;
if (filter_lc)
{
char *comm_lc = g_ascii_strdown(comm, -1);
char *pid_str = g_strdup_printf("%d", pid);
match = (strstr(comm_lc, filter_lc) != NULL || strstr(pid_str, filter_lc) != NULL);
g_free(comm_lc);
g_free(pid_str);
}
if (match)
{
ProcEntry *pe = g_new0(ProcEntry, 1);
pe->pid = pid;
pe->name = comm;
comm = NULL;
pe->state = pstate;
pe->cpu_pct = cpu_pct;
pe->mem_mb = (double)(MAX(0L, rss_pages) * page_kb) / 1024.0;
g_ptr_array_add(list, pe);
}
}
g_free(comm);
g_free(stat_buf);
}
g_dir_close(dir);
g_free(filter_lc);
g_hash_table_destroy(state->prev_proc_ticks);
state->prev_proc_ticks = next_ticks;
g_ptr_array_sort_with_data(list, cmp_proc_dynamic, state);
if (state->proc_count_lbl)
{
char *cnt = g_strdup_printf("%d processes running", total_procs);
gtk_label_set_text(GTK_LABEL(state->proc_count_lbl), cnt);
g_free(cnt);
}
GtkWidget *child = gtk_widget_get_first_child(state->proc_list_box);
while (child)
{
GtkWidget *next = gtk_widget_get_next_sibling(child);
gtk_box_remove(GTK_BOX(state->proc_list_box), child);
child = next;
}
guint limit = MIN(list->len, 65u);
for (guint i = 0; i < limit; i++)
{
ProcEntry *pe = g_ptr_array_index(list, i);
GtkWidget *row_btn = gtk_button_new();
gtk_widget_add_css_class(row_btn, "monitor-proc-row");
if (pe->pid == state->selected_pid)
gtk_widget_add_css_class(row_btn, "active");
GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
char *pid_s = g_strdup_printf("%d", pe->pid);
GtkWidget *l_pid = gtk_label_new(pid_s);
gtk_widget_set_size_request(l_pid, state->col_pid_w, -1);
gtk_widget_set_halign(l_pid, GTK_ALIGN_START);
gtk_label_set_ellipsize(GTK_LABEL(l_pid), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_pid, "monitor-proc-meta");
g_free(pid_s);
GtkWidget *l_name = gtk_label_new(pe->name);
gtk_widget_set_hexpand(l_name, TRUE);
gtk_widget_set_halign(l_name, GTK_ALIGN_START);
gtk_label_set_ellipsize(GTK_LABEL(l_name), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_name, "monitor-proc-name");
GtkWidget *l_state = gtk_label_new(format_proc_state(pe->state));
gtk_widget_set_size_request(l_state, state->col_state_w, -1);
gtk_widget_set_halign(l_state, GTK_ALIGN_CENTER);
gtk_label_set_ellipsize(GTK_LABEL(l_state), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_state, "monitor-proc-meta");
char *cpu_s = g_strdup_printf("%.1f%%", pe->cpu_pct);
GtkWidget *l_cpu = gtk_label_new(cpu_s);
gtk_widget_set_size_request(l_cpu, state->col_cpu_w, -1);
gtk_widget_set_halign(l_cpu, GTK_ALIGN_END);
gtk_label_set_ellipsize(GTK_LABEL(l_cpu), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_cpu, "monitor-proc-accent");
g_free(cpu_s);
char *mem_s = (pe->mem_mb >= 1024.0)
? g_strdup_printf("%.2f GiB", pe->mem_mb / 1024.0)
: g_strdup_printf("%.1f MiB", pe->mem_mb);
GtkWidget *l_mem = gtk_label_new(mem_s);
gtk_widget_set_size_request(l_mem, state->col_mem_w, -1);
gtk_widget_set_halign(l_mem, GTK_ALIGN_END);
gtk_label_set_ellipsize(GTK_LABEL(l_mem), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_mem, "monitor-proc-meta");
g_free(mem_s);
g_object_set_data(G_OBJECT(row_btn), "col-pid-lbl", l_pid);
g_object_set_data(G_OBJECT(row_btn), "col-state-lbl", l_state);
g_object_set_data(G_OBJECT(row_btn), "col-cpu-lbl", l_cpu);
g_object_set_data(G_OBJECT(row_btn), "col-mem-lbl", l_mem);
gtk_box_append(GTK_BOX(hbox), l_pid);
gtk_box_append(GTK_BOX(hbox), l_name);
gtk_box_append(GTK_BOX(hbox), l_state);
gtk_box_append(GTK_BOX(hbox), l_cpu);
gtk_box_append(GTK_BOX(hbox), l_mem);
gtk_button_set_child(GTK_BUTTON(row_btn), hbox);
ProcRowCtx *ctx = g_new0(ProcRowCtx, 1);
ctx->state = state;
ctx->pid = pe->pid;
ctx->name = g_strdup(pe->name);
ctx->row_btn = row_btn;
g_object_set_data_full(G_OBJECT(row_btn), "proc-ctx", ctx, free_row_ctx);
g_signal_connect(row_btn, "clicked", G_CALLBACK(on_proc_row_clicked), ctx);
gtk_box_append(GTK_BOX(state->proc_list_box), row_btn);
}
g_ptr_array_free(list, TRUE);
}
void monitor_procs_cleanup(MonitorState *state)
{
if (!state)
return;
if (state->prev_proc_ticks)
{
g_hash_table_destroy(state->prev_proc_ticks);
state->prev_proc_ticks = NULL;
}
g_free(state->selected_name);
state->selected_name = NULL;
}
