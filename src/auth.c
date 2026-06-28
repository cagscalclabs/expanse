/*
 *--------------------------------------
 * Program Name: Expanse
 * Author: Anthony Cagliano
 * License: GPL3
 * Description: Authentication primitives.
 *              The main loop owns lwip_service_events() and state checks;
 *              this file provides the callbacks and send helpers only.
 *--------------------------------------
*/

#include <string.h>
#include <stddef.h>

#include <fileioc.h>
#include <lwip.h>

#include "auth.h"

#define AUTH_OTP_EXPIRY_MS   45000u
#define AUTH_GAME_ACK        0x01u
#define AUTH_TLS_PAYLOAD_LEN (4u + AUTH_TOKEN_LEN)
#define AUTH_GAME_PAYLOAD_LEN (4u + AUTH_OTP_LEN)

/* -------------------------------------------------------------------------
 * Appvar scan & load
 * ---------------------------------------------------------------------- */

uint8_t auth_scan_appvars(char names[][9], uint8_t max_names)
{
    void    *vat_ptr = NULL;
    char    *av_name;
    uint8_t  count   = 0;

    while (count < max_names &&
           (av_name = ti_Detect(&vat_ptr, AUTH_MAGIC_STR)) != NULL)
    {
        uint8_t h = ti_Open(av_name, "r");
        if (!h)
            continue;

        size_t         sz  = ti_GetSize(h);
        const uint8_t *ptr = (const uint8_t *)ti_GetDataPtr(h);
        ti_Close(h);

        if (!ptr || sz < AUTH_APPVAR_MIN_SIZE)
            continue;
        if (memcmp(ptr, AUTH_MAGIC_STR, AUTH_MAGIC_LEN) != 0)
            continue;
        if (ptr[AUTH_MAGIC_LEN] != AUTH_VERSION)
            continue;

        uint8_t domain_len = ptr[AUTH_MAGIC_LEN + 1];
        size_t  required   = AUTH_MAGIC_LEN + 1u + 1u + domain_len + 4u + AUTH_TOKEN_LEN;
        if (domain_len == 0 || sz < required)
            continue;

        strncpy(names[count], av_name, 8);
        names[count][8] = '\0';
        count++;
    }

    return count;
}

auth_error_t auth_load_appvar(auth_ctx_t *ctx,
                              const char *av_name,
                              char *domain_out)
{
    if (!ctx || !av_name || !domain_out)
        return AUTH_ERR_NO_APPVAR;

    uint8_t h = ti_Open(av_name, "r");
    if (!h)
        return AUTH_ERR_NO_APPVAR;

    size_t         sz  = ti_GetSize(h);
    const uint8_t *ptr = (const uint8_t *)ti_GetDataPtr(h);
    ti_Close(h);

    if (!ptr || sz < AUTH_APPVAR_MIN_SIZE)
        return AUTH_ERR_NO_APPVAR;
    if (memcmp(ptr, AUTH_MAGIC_STR, AUTH_MAGIC_LEN) != 0)
        return AUTH_ERR_BAD_MAGIC;
    if (ptr[AUTH_MAGIC_LEN] != AUTH_VERSION)
        return AUTH_ERR_BAD_VERSION;

    uint8_t    domain_len = ptr[AUTH_MAGIC_LEN + 1];
    const char *domain    = (const char *)(ptr + AUTH_MAGIC_LEN + 2);
    size_t     required   = AUTH_MAGIC_LEN + 1u + 1u + domain_len + 4u + AUTH_TOKEN_LEN;

    if (domain_len == 0 || domain_len > AUTH_DOMAIN_MAX || sz < required)
        return AUTH_ERR_BAD_DOMAIN;

    memcpy(ctx->creds.domain, domain, domain_len);
    ctx->creds.domain[domain_len] = '\0';
    memcpy(domain_out, ctx->creds.domain, domain_len + 1u);

    const uint8_t *id_ptr = ptr + AUTH_MAGIC_LEN + 1u + 1u + domain_len;
    uint32_t account_id;
    memcpy(&account_id, id_ptr, 4);
    ctx->creds.account_id = account_id;

    memcpy(ctx->creds.token, id_ptr + 4, AUTH_TOKEN_LEN);

    return AUTH_OK;
}

/* -------------------------------------------------------------------------
 * TLS event callback
 * ---------------------------------------------------------------------- */

void auth_tls_event_cb(struct lwip_socket *sock,
                       lwip_socket_event_type_t type,
                       const void *ev_data,
                       void *arg)
{
    auth_ctx_t *ctx = (auth_ctx_t *)arg;

    if (type == LWIP_SOCKET_EV_STATE_CHANGE)
    {
        const lwip_socket_state_data_t *st =
            (const lwip_socket_state_data_t *)ev_data;
        if (!st)
            return;

        if (st->current == LWIP_STATUS_CONNECTED)
        {
            ctx->state = AUTH_STATE_TLS_CONNECTED;

            uint8_t  payload[AUTH_TLS_PAYLOAD_LEN];
            uint32_t id_le = ctx->creds.account_id;
            memcpy(payload, &id_le, 4);
            memcpy(payload + 4, ctx->creds.token, AUTH_TOKEN_LEN);
            lwip_error_t err = lwip_socket_write(sock, payload, AUTH_TLS_PAYLOAD_LEN);
            memset(payload, 0, sizeof(payload));

            if (err != LWIP_OK)
            {
                ctx->state = AUTH_STATE_ERROR;
                ctx->error = AUTH_ERR_TLS_SEND;
            }
            else
            {
                ctx->state = AUTH_STATE_TLS_SENT;
            }
        }
        else if (st->current == LWIP_STATUS_CLOSED ||
                 st->current == LWIP_STATUS_RESET)
        {
            if (ctx->state != AUTH_STATE_OTP_RECEIVED)
            {
                ctx->state = AUTH_STATE_ERROR;
                ctx->error = AUTH_ERR_TLS_CONNECT;
            }
        }
        return;
    }

    if (type == LWIP_SOCKET_EV_READABLE)
    {
        if (lwip_socket_available(sock) >= AUTH_OTP_LEN)
        {
            size_t got = lwip_socket_read(sock, ctx->otp, AUTH_OTP_LEN);
            if (got == AUTH_OTP_LEN)
            {
                ctx->otp_recv_ms = lwip_now_ms();
                ctx->state = AUTH_STATE_OTP_RECEIVED;
                lwip_socket_close(sock);
            }
            else
            {
                ctx->state = AUTH_STATE_ERROR;
                ctx->error = AUTH_ERR_TLS_CONNECT;
            }
        }
        return;
    }

    if (type == LWIP_SOCKET_EV_ERROR)
    {
        ctx->state = AUTH_STATE_ERROR;
        ctx->error = AUTH_ERR_TLS_CONNECT;
    }
}

/* -------------------------------------------------------------------------
 * Game TCP phase
 * ---------------------------------------------------------------------- */

auth_error_t auth_send_otp(auth_ctx_t *ctx, struct lwip_socket *sock)
{
    uint8_t      payload[AUTH_GAME_PAYLOAD_LEN];
    uint32_t     id_le;
    lwip_error_t err;

    if (!ctx || !sock)
        return AUTH_ERR_GAME_SEND;

    if ((uint32_t)(lwip_now_ms() - ctx->otp_recv_ms) > AUTH_OTP_EXPIRY_MS)
    {
        ctx->state = AUTH_STATE_ERROR;
        ctx->error = AUTH_ERR_OTP_TIMEOUT;
        return AUTH_ERR_OTP_TIMEOUT;
    }

    id_le = ctx->creds.account_id;
    memcpy(payload, &id_le, 4);
    memcpy(payload + 4, ctx->otp, AUTH_OTP_LEN);
    err = lwip_socket_write(sock, payload, AUTH_GAME_PAYLOAD_LEN);
    memset(payload, 0, sizeof(payload));

    if (err != LWIP_OK)
    {
        ctx->state = AUTH_STATE_ERROR;
        ctx->error = AUTH_ERR_GAME_SEND;
        return AUTH_ERR_GAME_SEND;
    }

    ctx->state = AUTH_STATE_GAME_SENT;
    return AUTH_OK;
}

void auth_on_game_response(auth_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (!ctx || !data || len < 1)
        return;

    if (data[0] == AUTH_GAME_ACK)
    {
        ctx->state = AUTH_STATE_LOGGED_IN;
        memset(ctx->creds.token, 0, AUTH_TOKEN_LEN);
        memset(ctx->otp, 0, AUTH_OTP_LEN);
    }
    else
    {
        ctx->state = AUTH_STATE_ERROR;
        ctx->error = AUTH_ERR_OTP_REJECTED;
    }
}

/* -------------------------------------------------------------------------
 * Utility
 * ---------------------------------------------------------------------- */

void auth_reset(auth_ctx_t *ctx)
{
    if (!ctx)
        return;
    memset(ctx, 0, sizeof(*ctx));
}
