/*
 * TurkishDPI - additions to the smart_* functions of app.h (smart.c).
 * The ones in app.h keep their meaning; these are for logging and for the
 * controller (smart_set_winner).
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
 * changes. The controller is the only source of the incumbent: smart_record
 * never changes it. A network's stored w= is the incumbent until the
 * controller names another; without one (a network learned before w=
 * existed) the order has no incumbent (learn_order with -1). */
void smart_set_winner(int preset);

#endif
