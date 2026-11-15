/*
 * TurkishDPI - additions to the smart_* functions of app.h (smart.c).
 * The ones in app.h keep their meaning; these are for logging and for the
 * controller's next version (smart_set_winner).
 */
#ifndef TURKISHDPI_SMART_H
#define TURKISHDPI_SMART_H

/* How the current network id was found (after smart_network_changed):
 * "mac", "prev" (MAC not answered once, same connection as before), "gw" (IPv4
 * gateway address), "iface" (PPPoE/VPN adapter), "unknown". Constant text. */
const char *smart_network_source(void);

/* [net_*] sections removed by the last pruning (0 = none, -1 = not run yet).
 * Pruning runs inside smart_network_changed: on its first call and whenever
 * a network without a section is joined. */
int smart_pruned(void);

/* The preset the controller decided to run on this network (call it where
 * a decision is announced). It is the incumbent of smart_order: it keeps
 * first place unless another preset is more than 20% faster or clearly more
 * reliable (learn_order). Stored per network as w=<N>, written only when it
 * changes. Until it is called in a process, the incumbent is the preset that
 * worked most recently (smart_record with ok). */
void smart_set_winner(int preset);

#endif
