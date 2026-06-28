#ifndef AUTH_H
#define AUTH_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Appvar scanner magic — used with ti_Detect() to find candidates. */
#define AUTH_MAGIC_STR       "EXPN"
#define AUTH_MAGIC_LEN       4
#define AUTH_VERSION         1

#define AUTH_DOMAIN_MAX      253
#define AUTH_TOKEN_LEN       32
#define AUTH_OTP_LEN         16

/* Appvar on-disk layout (variable length):
 *   [4]  magic "EXPN"
 *   [1]  version
 *   [1]  domain_len
 *   [N]  domain  (domain_len bytes, not NUL-terminated)
 *   [4]  account_id  (uint32, little-endian)
 *   [32] token
 */
#define AUTH_APPVAR_MIN_SIZE  43   /* magic+ver+len+1char+id+token */

#define AUTH_TLS_PORT        4370
#define AUTH_GAME_PORT       4371

typedef enum {
    AUTH_STATE_IDLE,
    AUTH_STATE_TLS_CONNECTING,
    AUTH_STATE_TLS_CONNECTED,
    AUTH_STATE_TLS_SENT,
    AUTH_STATE_OTP_RECEIVED,
    AUTH_STATE_GAME_SENT,
    AUTH_STATE_LOGGED_IN,
    AUTH_STATE_ERROR
} auth_state_t;

typedef enum {
    AUTH_OK,
    AUTH_ERR_NO_APPVAR,
    AUTH_ERR_BAD_MAGIC,
    AUTH_ERR_BAD_VERSION,
    AUTH_ERR_BAD_DOMAIN,
    AUTH_ERR_TLS_CONNECT,
    AUTH_ERR_TLS_SEND,
    AUTH_ERR_OTP_TIMEOUT,
    AUTH_ERR_OTP_REJECTED,
    AUTH_ERR_GAME_SEND
} auth_error_t;

typedef struct {
    char     domain[AUTH_DOMAIN_MAX + 1];
    uint32_t account_id;
    uint8_t  token[AUTH_TOKEN_LEN];
} auth_credentials_t;

typedef struct {
    auth_state_t       state;
    auth_error_t       error;
    auth_credentials_t creds;
    uint8_t            otp[AUTH_OTP_LEN];
    uint32_t           otp_recv_ms;
} auth_ctx_t;

/* Scan VAT for appvars carrying AUTH_MAGIC_STR with a valid layout.
 * Returns count found (capped at max_names). */
uint8_t auth_scan_appvars(char names[][9], uint8_t max_names);

/* Load a named appvar into ctx and write the domain to domain_out
 * (caller buffer, AUTH_DOMAIN_MAX+1 bytes). */
auth_error_t auth_load_appvar(auth_ctx_t *ctx,
                              const char *av_name,
                              char *domain_out);

/* Event callback — register this on the TLS socket with
 * lwip_socket_on_event(..., LWIP_SOCKET_EVENTF_ALL, auth_tls_event_cb, ctx).
 * Handles connect → send credentials → receive OTP → close TLS.
 * Advances ctx->state; your loop checks the state each iteration. */
void auth_tls_event_cb(struct lwip_socket *sock,
                       lwip_socket_event_type_t type,
                       const void *ev_data,
                       void *arg);

/* Send the OTP on the open game socket.
 * Call once ctx->state == AUTH_STATE_OTP_RECEIVED.
 * Returns AUTH_ERR_OTP_TIMEOUT if the 45s window has lapsed. */
auth_error_t auth_send_otp(auth_ctx_t *ctx, struct lwip_socket *sock);

/* Call from the game socket's event handler when the server ACK/NACK arrives. */
void auth_on_game_response(auth_ctx_t *ctx, const uint8_t *data, size_t len);

/* Zero all sensitive fields and reset state to IDLE. */
void auth_reset(auth_ctx_t *ctx);

#endif
