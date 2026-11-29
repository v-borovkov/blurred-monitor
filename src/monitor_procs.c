#include "monitor.h"
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void free_proc_entry(gpointer p)
{
    ProcEntry *e = (ProcEntry *)p;
    if (!e)
        return;
    g_free(e->name);
    g_free(e);
}

static gint cmp_proc_cpu(gconstpointer a, gconstpointer b)
{
    const ProcEntry *pa = *(const ProcEntry *const *)a;
    const ProcEntry *pb = *(const ProcEntry *const *)b;
    if (pb->cpu_pct > pa->cpu_pct) return 1;
    if (pb->cpu_pct < pa->cpu_pct) return -1;
    return (pb->mem_mb > pa->mem_mb) ? 1 : -1;
}

static gint cmp_proc_mem(gconstpointer a, gconstpointer b)
{
    const ProcEntry *pa = *(const ProcEntry *const *)a;
    const ProcEntry *pb = *(const ProcEntry *const *)b;
    if (pb->mem_mb > pa->mem_mb) return 1;
    if (pb->mem_mb < pa->mem_mb) return -1;
    return (pb->cpu_pct > pa->cpu_pct) ? 1 : -1;
}


static void on_proc_row_clicked(GtkButton *btn, gpointer user_data)
{
MonitorState *state = (MonitorState *)user_data;
int pid = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "proc-pid"));
state->selected_pid = pid;
if (state->end_proc_btn)
{
char *lbl = g_strdup_printf("End Process (PID %d)", pid);
gtk_button_set_label(GTK_BUTTON(state->end_proc_btn), lbl);
gtk_widget_set_sensitive(state->end_proc_btn, pid > 1);
g_free(lbl);
}
}
void monitor_procs_refresh(MonitorState *state)
{
if (!state || !state->proc_list_box)
return;
if (!state->prev_proc_ticks)
state->prev_proc_ticks = g_hash_table_new(g_direct_hash, g_direct_equal);
GDir *dir = g_dir_open("/proc", 0, NULL);
if (!dir)
return;
const char *filter_raw = state->proc_search ? gtk_editable_get_text(GTK_EDITABLE(state->proc_search)) : "";
char *filter_lc = (filter_raw && *filter_raw) ? g_ascii_strdown(filter_raw, -1) : NULL;
long page_kb = sysconf(_SC_PAGESIZE) / 1024;
if (page_kb <= 0) page_kb = 4;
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
/* Fields after ') ': state(3) ppid(4) pgrp(5) session(6) tty(7) tpgid(8) flags(9)
minflt(10) cminflt(11) majflt(12) cmajflt(13) utime(14) stime(15) cutime(16) cstime(17)
priority(18) nice(19) num_threads(20) itrealvalue(21) starttime(22) vsize(23) rss(24) */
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
cpu_pct = CLAMP(100.0 * (d_ticks / (double)state->prev_sys_ticks_delta) * (double)n_cpus, 0.0, 100.0 * n_cpus);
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
g_ptr_array_sort(list, state->sort_by_mem ? cmp_proc_mem : cmp_proc_cpu);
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
guint limit = MIN(list->len, 45u);
for (guint i = 0; i < limit; i++)
{
ProcEntry *pe = g_ptr_array_index(list, i);
GtkWidget *row_btn = gtk_button_new();
gtk_widget_add_css_class(row_btn, "monitor-proc-row");
if (pe->pid == state->selected_pid)
gtk_widget_add_css_class(row_btn, "active");
GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
char *pid_s = g_strdup_printf("%d", pe->pid);
GtkWidget *l_pid = gtk_label_new(pid_s);
gtk_widget_set_size_request(l_pid, 64, -1);
gtk_widget_set_halign(l_pid, GTK_ALIGN_START);
gtk_widget_add_css_class(l_pid, "monitor-proc-meta");
g_free(pid_s);
GtkWidget *l_name = gtk_label_new(pe->name);
gtk_widget_set_hexpand(l_name, TRUE);
gtk_widget_set_halign(l_name, GTK_ALIGN_START);
gtk_label_set_ellipsize(GTK_LABEL(l_name), PANGO_ELLIPSIZE_END);
gtk_widget_add_css_class(l_name, "monitor-proc-name");
char *cpu_s = g_strdup_printf("%.1f%%", pe->cpu_pct);
GtkWidget *l_cpu = gtk_label_new(cpu_s);
gtk_widget_set_size_request(l_cpu, 72, -1);
gtk_widget_set_halign(l_cpu, GTK_ALIGN_END);
gtk_widget_add_css_class(l_cpu, "monitor-proc-accent");
g_free(cpu_s);
char *mem_s = (pe->mem_mb >= 1024.0)
? g_strdup_printf("%.2f GiB", pe->mem_mb / 1024.0)
: g_strdup_printf("%.1f MiB", pe->mem_mb);
GtkWidget *l_mem = gtk_label_new(mem_s);
gtk_widget_set_size_request(l_mem, 88, -1);
gtk_widget_set_halign(l_mem, GTK_ALIGN_END);
gtk_widget_add_css_class(l_mem, "monitor-proc-meta");
g_free(mem_s);
gtk_box_append(GTK_BOX(hbox), l_pid);
gtk_box_append(GTK_BOX(hbox), l_name);
gtk_box_append(GTK_BOX(hbox), l_cpu);
gtk_box_append(GTK_BOX(hbox), l_mem);
gtk_button_set_child(GTK_BUTTON(row_btn), hbox);
g_object_set_data(G_OBJECT(row_btn), "proc-pid", GINT_TO_POINTER(pe->pid));
g_signal_connect(row_btn, "clicked", G_CALLBACK(on_proc_row_clicked), state);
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
}
