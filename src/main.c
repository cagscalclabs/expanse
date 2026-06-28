/*
 *---------------------------------------------
 * Program Name: Expanse
 * Author: Anthony Cagliano
 * License: GPL3
 * Description: Space combat RT strategy game
 *---------------------------------------------
*/
#include <stdbool.h>
#include <stdint.h>
#include <lwip.h>

#include "gui.h"
#include "network.h"
#include "auth.h"

enum {
    DONE_GAMEDATA_ALLOC,
    DONE_NETWORK_UP,
    DONE_SOCKETS_CREATED,
    DONE_CALLBACKS_ASSIGNED,

};

struct _gamedata {
    bool do_exit_game:1;        // when set, game should exit
    bool do_server:1;           // when set, loop server logic
    bool do_text_input:1;       // when set, tick text input
    chat servername[AUTH_DOMAIN_MAX + 1];
    netstate_t netstate;
};

int main(void)
{
    struct lwip_socket auth_tls_sock;
    struct lwip_socket game_socket;
    uint16_t actionflags = 0;
    auth_ctx_t auth_ctx = {0};
    struct _gamedata *gamedata;
    if (!lwip_start()) return 1;

    // allocate gamedata struct off lwip heap
    if(!(gamedata = mem_request(sizeof(struct _gamedata))))
        goto exit;
    memset(gamedata, 0, sizeof(struct _gamedata));

    actionflags |= (1 << DONE_GAMEDATA_ALLOC);

    if (!lwip_network_up()) goto exit;
    actionflags |= (1 << DONE_NETWORK_UP);

    // game socket
    if (
        (lwip_socket_create(&game_socket, LWIP_SOCKET_TCP, LWIP_NETIF_EXT, NULL, 30000) != LWIP_OK) ||
        (lwip_socket_create(&auth_tls_sock, LWIP_SOCKET_ALTCP_TLS,
                           LWIP_NETIF_EXT, NULL, 0) != LWIP_OK))
        goto exit;

    actionflags |= (1 << DONE_SOCKETS_CREATED);

    // set network callback
    lwip_socket_on_event(&socket,
                             LWIP_SOCKET_EVENTF_STATE_CHANGE |
                                 LWIP_SOCKET_EVENTF_IO,
                             net_event_cb_fn);
    lwip_socket_on_event(&auth_tls_sock, LWIP_SOCKET_EVENTF_ALL,
                             auth_tls_on_event, ctx);

    actionflags |= (1 << DONE_CALLBACKS_ASSIGNED);
    do
    {
        char av_names[4][9];
        uint8_t av_count = auth_scan_appvars(av_names, 4);
        if (!av_count || auth_load_appvar(&auth_ctx, av_names[0], server) != AUTH_OK)
            goto exit;

        if (lwip_socket_connect(&auth_tls_sock, servername, 80) != LWIP_OK)
            goto exit;
        /*
        // call this after the actual TLS login
        if (lwip_socket_connect(&game_socket, "cagscalc", 80) != LWIP_OK)
            goto exit;
            */

        do
        {
            lwip_poll_events();
        } while (gamedata.do_server);
    } while(!gamedata.do_exit_game);

    lwip_stop();
}
