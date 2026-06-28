#ifndef NETWORK_H
#define NETWORK_H

#include <lwip.h>

typedef enum _netstate_t {
    STATE_PREGAME,
    STATE_SOCKET_CONNECTING,
    STATE_SOCKET_CONNECTED,
    STATE_AWAITING_LOGIN,
    STATE_LOGGED_IN,
    STATE_DISCONNECTING,
    STATE_DISCONNECTED
} netstate_t;

void net_init(void);
void net_poll(void);
void net_cleanup(void);

#endif
