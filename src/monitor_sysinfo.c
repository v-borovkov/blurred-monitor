#include "monitor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>

static void push_history(double *arr, int len, double val)
{
    memmove(arr, arr + 1, sizeof(double) * (size_t)(len - 1));
    arr[len - 1] = val;
}

static void read_cpu_model_and_cores(MonitorState *state)
{
    state->cpu_cores = (int)g_get_num_processors();
    char *contents = NULL;
    if (g_file_get_contents("/proc/cpuinfo", &contents, NULL, NULL))
    {
        char **lines = g_strsplit(contents, "\n", -1);
        for (int i = 0; lines && lines[i]; i++)
        {
            if (g_str_has_prefix(lines[i], "model name"))
            {
                char *colon = strchr(lines[i], ':');
                if (colon)
                {
                    g_free(state->cpu_model);
                    state->cpu_model = g_strdup(g_strstrip(colon + 1));
                    break;
                }
            }
        }
        g_strfreev(lines);
        g_free(contents);
    }
    if (!state->cpu_model)
        state->cpu_model = g_strdup("Processor");
}

static void poll_cpu(MonitorState *state)
{
    char *contents = NULL;
    if (!g_file_get_contents("/proc/stat", &contents, NULL, NULL))
        return;

    guint64 user = 0, nice = 0, sys = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    if (sscanf(contents, "cpu  %lu %lu %lu %lu %lu %lu %lu %lu",
               &user, &nice, &sys, &idle, &iowait, &irq, &softirq, &steal) >= 4)
    {
        guint64 idle_all = idle + iowait;
        guint64 total = user + nice + sys + idle + iowait + irq + softirq + steal;

        if (state->prev_cpu_total > 0 && total > state->prev_cpu_total)
        {
            guint64 total_d = total - state->prev_cpu_total;
            guint64 idle_d = (idle_all >= state->prev_cpu_idle) ? (idle_all - state->prev_cpu_idle) : 0;
            state->prev_sys_ticks_delta = total_d;
            state->cur_cpu_pct = CLAMP(100.0 * (double)(total_d - idle_d) / (double)total_d, 0.0, 100.0);
        }
        state->prev_cpu_total = total;
        state->prev_cpu_idle = idle_all;
    }
    g_free(contents);
    push_history(state->cpu_hist, HISTORY_LEN, state->cur_cpu_pct);

    char *load = NULL;
    if (g_file_get_contents("/proc/loadavg", &load, NULL, NULL))
    {
        double l1 = 0, l5 = 0, l15 = 0;
        if (sscanf(load, "%lf %lf %lf", &l1, &l5, &l15) == 3)
        {
            g_free(state->load_avg_str);
            state->load_avg_str = g_strdup_printf("%.2f, %.2f, %.2f", l1, l5, l15);
        }
        g_free(load);
    }
}

static void poll_mem(MonitorState *state)
{
    char *contents = NULL;
    if (!g_file_get_contents("/proc/meminfo", &contents, NULL, NULL))
        return;

    guint64 mem_total = 0, mem_avail = 0, swap_total = 0, swap_free = 0;
    char **lines = g_strsplit(contents, "\n", -1);
    for (int i = 0; lines && lines[i]; i++)
    {
        sscanf(lines[i], "MemTotal: %lu kB", &mem_total);
        sscanf(lines[i], "MemAvailable: %lu kB", &mem_avail);
        sscanf(lines[i], "SwapTotal: %lu kB", &swap_total);
        sscanf(lines[i], "SwapFree: %lu kB", &swap_free);
    }
    g_strfreev(lines);
    g_free(contents);

    if (mem_total > 0)
    {
        guint64 used = (mem_total >= mem_avail) ? (mem_total - mem_avail) : 0;
        state->mem_total_gb = (double)mem_total / (1024.0 * 1024.0);
        state->mem_used_gb = (double)used / (1024.0 * 1024.0);
        state->cur_mem_pct = CLAMP(100.0 * (double)used / (double)mem_total, 0.0, 100.0);
    }
    if (swap_total > 0)
    {
        guint64 sused = (swap_total >= swap_free) ? (swap_total - swap_free) : 0;
        state->swap_total_gb = (double)swap_total / (1024.0 * 1024.0);
        state->swap_used_gb = (double)sused / (1024.0 * 1024.0);
    }
    push_history(state->mem_hist, HISTORY_LEN, state->cur_mem_pct);
}

static void poll_net(MonitorState *state)
{
    char *contents = NULL;
    if (!g_file_get_contents("/proc/net/dev", &contents, NULL, NULL))
        return;

    guint64 rx_sum = 0, tx_sum = 0;
    char **lines = g_strsplit(contents, "\n", -1);
    for (int i = 2; lines && lines[i]; i++)
    {
        char *colon = strchr(lines[i], ':');
        if (!colon)
            continue;
        *colon = '\0';
        char *iface = g_strstrip(lines[i]);
        if (g_strcmp0(iface, "lo") == 0)
            continue;

        guint64 rx = 0, tx = 0, d1 = 0, d2 = 0, d3 = 0, d4 = 0, d5 = 0, d6 = 0, d7 = 0;
        if (sscanf(colon + 1, "%lu %lu %lu %lu %lu %lu %lu %lu %lu",
                   &rx, &d1, &d2, &d3, &d4, &d5, &d6, &d7, &tx) == 9)
        {
            rx_sum += rx;
            tx_sum += tx;
        }
    }
    g_strfreev(lines);
    g_free(contents);

    if (state->prev_rx_bytes > 0 && rx_sum >= state->prev_rx_bytes)
        state->cur_rx_kbps = (double)(rx_sum - state->prev_rx_bytes) / 1024.0;
    if (state->prev_tx_bytes > 0 && tx_sum >= state->prev_tx_bytes)
        state->cur_tx_kbps = (double)(tx_sum - state->prev_tx_bytes) / 1024.0;

    state->prev_rx_bytes = rx_sum;
    state->prev_tx_bytes = tx_sum;

    push_history(state->net_rx_hist, HISTORY_LEN, state->cur_rx_kbps);
    push_history(state->net_tx_hist, HISTORY_LEN, state->cur_tx_kbps);
}

static char *build_system_summary_text(void)
{
    struct utsname uts;
    memset(&uts, 0, sizeof(uts));
    uname(&uts);

    double up_sec = 0;
    char *up_str = NULL;
    if (g_file_get_contents("/proc/uptime", &up_str, NULL, NULL))
    {
        sscanf(up_str, "%lf", &up_sec);
        g_free(up_str);
    }
    int hrs = (int)(up_sec / 3600.0);
    int mins = ((int)up_sec % 3600) / 60;

    struct statvfs vfs;
    double root_used_gb = 0, root_tot_gb = 0;
    if (statvfs("/", &vfs) == 0 && vfs.f_blocks > 0)
    {
        root_tot_gb = (double)(vfs.f_blocks * vfs.f_frsize) / (1024.0 * 1024.0 * 1024.0);
        double free_gb = (double)(vfs.f_bavail * vfs.f_frsize) / (1024.0 * 1024.0 * 1024.0);
        root_used_gb = MAX(0.0, root_tot_gb - free_gb);
    }

    return g_strdup_printf("Host: %s   •   Kernel: %s %s   •   Uptime: %dh %dm   •   Root Disk: %.1f / %.1f GiB",
                           uts.nodename[0] ? uts.nodename : "localhost",
                           uts.sysname[0] ? uts.sysname : "Linux",
                           uts.release[0] ? uts.release : "",
                           hrs, mins, root_used_gb, root_tot_gb);
}

void monitor_sysinfo_init(MonitorState *state)
{
    read_cpu_model_and_cores(state);
    poll_cpu(state);
    poll_mem(state);
    poll_net(state);
}

void monitor_sysinfo_poll(MonitorState *state)
{
    poll_cpu(state);
    poll_mem(state);
    poll_net(state);

    if (state->cpu_val_lbl)
    {
        char *txt = g_strdup_printf("%.1f%%", state->cur_cpu_pct);
        gtk_label_set_text(GTK_LABEL(state->cpu_val_lbl), txt);
        g_free(txt);
    }
    if (state->cpu_sub_lbl)
    {
        char *sub = g_strdup_printf("%d Threads  •  Load: %s  •  %s",
                                    state->cpu_cores,
                                    state->load_avg_str ? state->load_avg_str : "0.00",
                                    state->cpu_model ? state->cpu_model : "");
        gtk_label_set_text(GTK_LABEL(state->cpu_sub_lbl), sub);
        g_free(sub);
    }
    if (state->cpu_graph)
        gtk_widget_queue_draw(state->cpu_graph);

    if (state->mem_val_lbl)
    {
        char *txt = g_strdup_printf("%.1f / %.1f GiB (%.0f%%)",
                                    state->mem_used_gb, state->mem_total_gb, state->cur_mem_pct);
        gtk_label_set_text(GTK_LABEL(state->mem_val_lbl), txt);
        g_free(txt);
    }
    if (state->mem_sub_lbl)
    {
        char *sub = (state->swap_total_gb > 0.01)
                        ? g_strdup_printf("Swap: %.2f / %.2f GiB", state->swap_used_gb, state->swap_total_gb)
                        : g_strdup("Swap: Disabled / 0 GiB");
        gtk_label_set_text(GTK_LABEL(state->mem_sub_lbl), sub);
        g_free(sub);
    }
    if (state->mem_graph)
        gtk_widget_queue_draw(state->mem_graph);

    if (state->net_val_lbl)
    {
        char *txt = (state->cur_rx_kbps >= 1024.0)
                        ? g_strdup_printf("↓ %.2f MB/s   ↑ %.1f KB/s", state->cur_rx_kbps / 1024.0, state->cur_tx_kbps)
                        : g_strdup_printf("↓ %.1f KB/s   ↑ %.1f KB/s", state->cur_rx_kbps, state->cur_tx_kbps);
        gtk_label_set_text(GTK_LABEL(state->net_val_lbl), txt);
        g_free(txt);
    }
    if (state->net_graph)
        gtk_widget_queue_draw(state->net_graph);

    if (state->sys_info_lbl)
    {
        char *sys_txt = build_system_summary_text();
        gtk_label_set_text(GTK_LABEL(state->sys_info_lbl), sys_txt);
        g_free(sys_txt);
    }
}

void monitor_sysinfo_cleanup(MonitorState *state)
{
    if (!state)
        return;
    g_free(state->cpu_model);
    g_free(state->load_avg_str);
    state->cpu_model = NULL;
    state->load_avg_str = NULL;
}
