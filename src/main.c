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
#include <string.h>
#include <lwip.h>

#include "gui.h"
#include "network.h"
#include "auth.h"

/* Tracks which teardown steps are needed on exit. */
enum
{
    DONE_GAMEDATA_ALLOC,
    DONE_NETWORK_UP,
    DONE_CALLBACKS_ASSIGNED,
};

struct _gamedata {
    bool do_exit_game : 1;
    bool do_server : 1;
    bool do_text_input : 1;
    char servername[AUTH_DOMAIN_MAX + 1];
    netstate_t netstate;

    /* Both sockets live here so callbacks can reach them via arg. */
    struct lwip_socket auth_tls_sock;
    struct lwip_socket game_socket;
    auth_ctx_t auth_ctx;
};

/* Forward declarations for the two socket callbacks. */
static void auth_tls_cb(struct lwip_socket *sock,
                        lwip_socket_event_type_t type,
                        const void *ev_data, void *arg);
static void game_cb(struct lwip_socket *sock,
                    lwip_socket_event_type_t type,
                    const void *ev_data, void *arg);

/* -------------------------------------------------------------------------
 * TLS auth callback
 * Delegates to auth.c for state transitions.
 * Creates and connects the game socket once the OTP is in hand.
 * ---------------------------------------------------------------------- */
static void auth_tls_cb(struct lwip_socket *sock,
                        lwip_socket_event_type_t type,
                        const void *ev_data, void *arg)
{
    struct _gamedata *gd = (struct _gamedata *)arg;

    /* Let auth.c handle state machine transitions. */
    auth_tls_event_cb(sock, type, ev_data, &gd->auth_ctx);

    /* Once the OTP is received, open the game socket. */
    if (gd->auth_ctx.state == AUTH_STATE_OTP_RECEIVED)
    {
        if (lwip_socket_create(&gd->game_socket, LWIP_SOCKET_TCP,
                               LWIP_NETIF_EXT, NULL, 30000) != LWIP_OK)
        {
            gd->auth_ctx.state = AUTH_STATE_ERROR;
            gd->auth_ctx.error = AUTH_ERR_GAME_SEND;
            return;
        }
        lwip_socket_on_event(&gd->game_socket,
                             LWIP_SOCKET_EVENTF_STATE_CHANGE |
                                 LWIP_SOCKET_EVENTF_IO |
                                 LWIP_SOCKET_EVENTF_ERROR,
                             game_cb, gd);

        if (lwip_socket_connect(&gd->game_socket,
                                gd->servername, AUTH_GAME_PORT) != LWIP_OK)
        {
            gd->auth_ctx.state = AUTH_STATE_ERROR;
            gd->auth_ctx.error = AUTH_ERR_GAME_SEND;
        }
    }
}

/* -------------------------------------------------------------------------
 * Game socket callback
 * ---------------------------------------------------------------------- */
static void game_cb(struct lwip_socket *sock,
                    lwip_socket_event_type_t type,
                    const void *ev_data, void *arg)
{
    struct _gamedata *gd = (struct _gamedata *)arg;

    if (type == LWIP_SOCKET_EV_STATE_CHANGE)
    {
        const lwip_socket_state_data_t *st =
            (const lwip_socket_state_data_t *)ev_data;
        if (!st)
            return;

        if (st->current == LWIP_STATUS_CONNECTED)
        {
            /* Connected — send the OTP immediately. */
            gd->netstate = STATE_AWAITING_LOGIN;
            auth_send_otp(&gd->auth_ctx, sock);
        }
        else if (st->current == LWIP_STATUS_CLOSED ||
                 st->current == LWIP_STATUS_RESET)
        {
            gd->netstate = STATE_DISCONNECTED;
            gd->do_server = false;
        }
        return;
    }

    if (type == LWIP_SOCKET_EV_IO)
    {
        if (gd->netstate == STATE_AWAITING_LOGIN)
        {
            uint8_t buf[1];
            if (lwip_socket_read(sock, buf, 1) == 1)
            {
                auth_on_game_response(&gd->auth_ctx, buf, 1);
                if (gd->auth_ctx.state == AUTH_STATE_LOGGED_IN)
                    gd->netstate = STATE_LOGGED_IN;
                else
                {
                    gd->netstate  = STATE_DISCONNECTED;
                    gd->do_server = false;
                }
            }
        }
        else
        {
            net_poll(sock);
        }
        return;
    }

    if (type == LWIP_SOCKET_EV_ERROR)
    {
        gd->netstate = STATE_DISCONNECTED;
        gd->do_server = false;
    }
}

/* -------------------------------------------------------------------------
 * Main
 * ---------------------------------------------------------------------- */
int main(void)
{
    uint16_t actionflags = 0;
    struct _gamedata *gamedata = NULL;

    if (!lwip_start()) return 1;

    gamedata = (struct _gamedata *)mem_request(sizeof(struct _gamedata));
    if (!gamedata)
        goto exit;
    memset(gamedata, 0, sizeof(struct _gamedata));
    actionflags |= (1 << DONE_GAMEDATA_ALLOC);

    if (!lwip_network_up()) goto exit;
    actionflags |= (1 << DONE_NETWORK_UP);

    actionflags |= (1 << DONE_CALLBACKS_ASSIGNED);

    do
    {
        /* Server selection — runs every outer iteration so the user can
         * pick a different appvar after backing out of a session. */
        av_count = auth_scan_appvars(av_names, 4);
        if (!av_count)
            goto exit;
        if (auth_load_appvar(&gamedata->auth_ctx, av_names[0],
                             gamedata->servername) != AUTH_OK)
            goto exit;

        /* Fresh TLS socket each session — the previous one was closed and
         * destroyed inside auth_tls_cb once the OTP was received. */
        if (lwip_socket_create(&gamedata->auth_tls_sock, LWIP_SOCKET_ALTCP_TLS,
                               LWIP_NETIF_EXT, NULL, 0) != LWIP_OK)
            goto exit;

        lwip_socket_on_event(&gamedata->auth_tls_sock, LWIP_SOCKET_EVENTF_ALL,
                             auth_tls_cb, gamedata);

        /* Reset only session-transient state; creds are repopulated above. */
        gamedata->netstate = STATE_PREGAME;
        gamedata->do_server = true;
        memset(gamedata->auth_ctx.otp, 0, AUTH_OTP_LEN);
        gamedata->auth_ctx.otp_recv_ms = 0;
        gamedata->auth_ctx.state = AUTH_STATE_IDLE;
        gamedata->auth_ctx.error = AUTH_OK;

        if (lwip_socket_connect(&gamedata->auth_tls_sock,
                                gamedata->servername,
                                AUTH_TLS_PORT) != LWIP_OK)
            goto exit;

        /* Single game loop — callbacks drive all state transitions. */
        do
        {
            lwip_service_events();
        } while (gamedata->do_server);

        /* Clean up the game socket before the next session. */
        lwip_socket_destroy(&gamedata->game_socket);

    } while (!gamedata->do_exit_game);

exit:
    if (actionflags & (1 << DONE_GAMEDATA_ALLOC))
        mem_release(gamedata);
    lwip_stop();
    return 0;
}
