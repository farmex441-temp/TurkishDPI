/*
 * TurkishDPI - additions to the smart_* functions of app.h (smart.c).
 * The ones in app.h keep their meaning; these are for logging.
 */
#ifndef TURKISHDPI_SMART_H
#define TURKISHDPI_SMART_H

/* How the current network id was found (after smart_network_changed):
 * "mac", "prev" (MAC not answered now, same gateway as before), "gw" (IPv4
 * gateway address), "iface" (PPPoE/VPN adapter), "unknown". Constant text. */
const char *smart_network_source(void);

/* [net_*] sections removed by the last pruning (0 = none, -1 = not run yet).
 * Pruning runs inside smart_network_changed: on its first call and whenever
 * a network without a section is joined. */
int smart_pruned(void);

#endif
