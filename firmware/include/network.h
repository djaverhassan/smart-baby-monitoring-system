#pragma once
#include <stdbool.h>
typedef enum {
    NET_START, NET_LOCAL, NET_CONFIG, NET_RADIO, NET_JOIN, NET_DHCP, NET_LAN, NET_LOST
} NetState;
void network_create(void);
bool network_receive(NetState *state);
const char *network_name(NetState state);
