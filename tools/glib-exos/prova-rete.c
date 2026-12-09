/* tools/glib-exos/prova-rete.c - GLib's network monitor on EX-OS (D20c):
 * with <linux/netlink.h> in the libc GLib builds GNetworkMonitorNetlink.
 * GLib 2.90 picks GNetworkMonitorSystemd, a GNetworkMonitorNetlink that
 * asks systemd-networkd over D-Bus first and falls back to netlink: until
 * that try ends "available" is FALSE by design, so it is read again once
 * the loop runs. Its type, "available", can_reach, then the gateway taken away and put
 * back with ipcfg: "network-changed" must say FALSE, then TRUE. Every line
 * starts with "RETE". */
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>

static GMainLoop *g_ciclo;
static int        g_passo, g_visto_no, g_visto_si;

static void cambiata(GNetworkMonitor *m, gboolean disponibile, gpointer d)
{
    (void)m; (void)d;
    printf("RETE cambiata: disponibile %d\n", disponibile);
    fflush(stdout);
    if (!disponibile) g_visto_no = 1;
    else if (g_visto_no) g_visto_si = 1;
}

static int raggiunge(GNetworkMonitor *m, const char *ip)
{
    GSocketAddress *a = g_inet_socket_address_new_from_string(ip, 80);
    GError         *e = NULL;
    int             r = g_network_monitor_can_reach(m, G_SOCKET_CONNECTABLE(a), NULL, &e);

    printf("RETE can_reach %s: %d%s%s\n", ip, r, e ? " - " : "", e ? e->message : "");
    if (e) g_error_free(e);
    g_object_unref(a);
    return r;
}

static gboolean passo(gpointer d)
{
    GNetworkMonitor *m = d;

    switch (g_passo++) {
    case 0:
        printf("RETE disponibile nel ciclo %d\n", g_network_monitor_get_network_available(m));
        printf("RETE tolgo il gateway\n"); fflush(stdout);
        system("/bin/ipcfg -a 10.0.2.15 -m 255.255.255.0 -g 0.0.0.0 > /dev/null");
        return TRUE;
    case 1: case 2: case 3: case 4: case 5:
        if (!g_visto_no) return TRUE;
        printf("RETE disponibile senza gateway: %d\n", g_network_monitor_get_network_available(m));
        raggiunge(m, "8.8.8.8");
        raggiunge(m, "10.0.2.3");
        printf("RETE rimetto il gateway\n"); fflush(stdout);
        system("/bin/ipcfg -a 10.0.2.15 -m 255.255.255.0 -g 10.0.2.2 > /dev/null");
        g_passo = 10;
        return TRUE;
    default:
        if (!g_visto_si && g_passo < 20) return TRUE;
        g_main_loop_quit(g_ciclo);
        return FALSE;
    }
}

int main(void)
{
    GNetworkMonitor *m = g_network_monitor_get_default();

    printf("RETE monitor %s netlink %d\n", G_OBJECT_TYPE_NAME(m),
           g_type_is_a(G_OBJECT_TYPE(m), g_type_from_name("GNetworkMonitorNetlink")));
    printf("RETE disponibile %d\n", g_network_monitor_get_network_available(m));
    raggiunge(m, "8.8.8.8");
    raggiunge(m, "10.0.2.2");
    g_signal_connect(m, "network-changed", G_CALLBACK(cambiata), NULL);
    g_ciclo = g_main_loop_new(NULL, FALSE);
    g_timeout_add(500, passo, m);
    g_main_loop_run(g_ciclo);
    printf("RETE fine: tolto %d rimesso %d\n", g_visto_no, g_visto_si);
    return 0;
}
