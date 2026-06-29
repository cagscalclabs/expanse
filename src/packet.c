/*
 *--------------------------------------
 * Program Name: Expanse
 * Author: Anthony Cagliano
 * License: GPL3
 * Description: Packet framing — [uint16 len][uint8 id][data]
 *--------------------------------------
*/

#include <lwip.h>
#include "packet.h"

/* Forward declarations for server→client packet handlers. */
static game_error_t handle_admin(void *pkt_data, void *arg);
static game_error_t handle_pong (void *pkt_data, void *arg);
static game_error_t handle_login(void *pkt_data, void *arg);

/* Dispatch table — indexed by pkt_server_id_t. */
static packet_handler_fn_t recv_handlers[] = {
    handle_admin,   /* 0x00  PKT_S_ADMIN */
    handle_pong,    /* 0x01  PKT_S_PONG  */
    handle_login,   /* 0x02  PKT_S_LOGIN */
};

#define RECV_HANDLER_COUNT \
    (sizeof(recv_handlers) / sizeof(recv_handlers[0]))

/* -------------------------------------------------------------------------
 * Handlers (stubs — fill in as the protocol grows)
 * ---------------------------------------------------------------------- */

static game_error_t handle_admin(void *pkt_data, void *arg)
{
    (void)pkt_data; (void)arg;
    return ERR_OK;
}

static game_error_t handle_pong(void *pkt_data, void *arg)
{
    (void)pkt_data; (void)arg;
    return ERR_OK;
}

static game_error_t handle_login(void *pkt_data, void *arg)
{
    (void)pkt_data; (void)arg;
    return ERR_OK;
}

/* -------------------------------------------------------------------------
 * Framing
 * ---------------------------------------------------------------------- */

bool pkt_available(struct lwip_socket *sock)
{
    if (!sock) return false;

    size_t avail = lwip_socket_available(sock);
    if (avail < PACKET_HEADER_SIZE) return false;

    uint8_t hdr[2];
    if (lwip_socket_peek(sock, hdr, 2) < 2) return false;

    uint16_t total_len = (uint16_t)(hdr[0] | ((uint16_t)hdr[1] << 8));
    return avail >= total_len;
}

bool pkt_recv(struct lwip_socket *sock, gamepacket_t *pkt, void *arg)
{
    if (!sock || !pkt) return false;

    uint8_t hdr[PACKET_HEADER_SIZE];
    if (lwip_socket_read(sock, hdr, PACKET_HEADER_SIZE) != PACKET_HEADER_SIZE)
        return false;

    pkt->len = (uint16_t)(hdr[0] | ((uint16_t)hdr[1] << 8));
    pkt->id  = hdr[2];

    uint16_t data_len = (uint16_t)(pkt->len - PACKET_HEADER_SIZE);
    if (data_len)
    {
        if (lwip_socket_read(sock, pkt->data, data_len) != data_len)
            return false;
    }

    if (pkt->id < RECV_HANDLER_COUNT && recv_handlers[pkt->id])
        recv_handlers[pkt->id](pkt->data, arg);

    return true;
}

bool pkt_send(struct lwip_socket *sock, uint8_t id,
              const uint8_t *data, uint16_t data_len)
{
    if (!sock) return false;

    uint16_t total_len = (uint16_t)(PACKET_HEADER_SIZE + data_len);
    uint8_t  hdr[PACKET_HEADER_SIZE];
    hdr[0] = (uint8_t)(total_len & 0xFF);
    hdr[1] = (uint8_t)(total_len >> 8);
    hdr[2] = id;

    if (lwip_socket_write(sock, hdr, PACKET_HEADER_SIZE) != LWIP_OK)
        return false;
    if (data_len && data)
        return lwip_socket_write(sock, data, data_len) == LWIP_OK;
    return true;
}
