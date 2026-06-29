#ifndef PACKET_H
#define PACKET_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * Wire format:
 *   [2]  len  (uint16_t LE) — total record length including these 2 bytes
 *   [1]  id   (uint8_t)
 *   [N]  data (len - 3 bytes)
 *
 * Minimum valid packet: len == 3 (no data).
 */

#define PACKET_HEADER_SIZE  3u

typedef enum {
    ERR_OK = 0,
} game_error_t;

typedef game_error_t (*packet_handler_fn_t)(void *pkt_data, void *arg);

/* Packet IDs — client → server */
typedef enum {
    PKT_C_ADMIN = 0x00,    /* admin commands      */
    PKT_C_PING  = 0x01,    /* keepalive           */
    PKT_C_LOGIN = 0x02,    /* send OTP            */
} pkt_client_id_t;

/* Packet IDs — server → client */
typedef enum {
    PKT_S_ADMIN = 0x00,
    PKT_S_PONG  = 0x01,
    PKT_S_LOGIN = 0x02,    /* login ack/nack      */
} pkt_server_id_t;

typedef struct {
    uint16_t len;
    uint8_t  id;
    union {
        /* Per-packet structs go here as the protocol grows. */
        uint8_t data[];
    };
} gamepacket_t;

/* Returns true if a complete packet is sitting in the lwIP ring. */
bool pkt_available(struct lwip_socket *sock);

/* Read one complete packet from sock into pkt, then dispatch to
 * recv_handlers[pkt->id], passing pkt->data and arg.
 * Caller must confirm pkt_available() first. */
bool pkt_recv(struct lwip_socket *sock, gamepacket_t *pkt, void *arg);

/* Send a packet. data may be NULL when data_len == 0. */
bool pkt_send(struct lwip_socket *sock, uint8_t id,
              const uint8_t *data, uint16_t data_len);

#endif
