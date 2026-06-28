/*
 *--------------------------------------
 * Program Name: Expanse
 * Author: Anthony Cagliano
 * License: GPL3
 * Description: GUI scene tree
 *--------------------------------------
*/

#include <string.h>
#include <lwip.h>

#include "gui.h"

/* -------------------------------------------------------------------------
 * Async string input
 * ---------------------------------------------------------------------- */

static const char key_table[GUI_INPUT_MODE_COUNT][39] = {
    "\"wrmh\0\0?\0vqlg\0\0.zupkfc\0 ytojeb\0\0xsnida",
    "\"WRMH\0\0?\0VQLG\0\0:ZUPKFC\0 YTOJEB\0\0XSNIDA",
    ("+-*/^\0\0?369)\0\0\0.258(\0\0\0"
     "0147,"),
};

char gui_key_to_char(uint8_t key, gui_input_mode_t mode)
{
    if ((unsigned)mode >= GUI_INPUT_MODE_COUNT || key < 0x0A || key > 0x2F)
        return '\0';
    return key_table[mode][key - 0x0A];
}

void gui_input_init(gui_input_t *in)
{
    if (!in) return;
    memset(in, 0, sizeof(*in));
    in->mode = GUI_INPUT_MODE_LOWER;
}

bool gui_input_handle_key(gui_input_t *in, uint8_t key)
{
    if (!in) return false;

    if (key == 0x30) {  /* sk_Alpha */
        in->mode = (gui_input_mode_t)((in->mode + 1u) % GUI_INPUT_MODE_COUNT);
        in->upper_once = false;
        return true;
    }
    if (key == 0x09) {  /* sk_GraphVar */
        in->upper_once = true;
        return true;
    }
    if (key == 0x08) {  /* sk_Del */
        if (!in->len) return false;
        in->buf[--in->len] = '\0';
        return true;
    }

    gui_input_mode_t m = in->upper_once ? GUI_INPUT_MODE_UPPER : in->mode;
    char c = gui_key_to_char(key, m);
    if (c) in->upper_once = false;
    if (c && in->len + 1 < GUI_INPUT_MAX) {
        in->buf[in->len++] = c;
        in->buf[in->len]   = '\0';
        return true;
    }
    return false;
}

void gui_input_clear(gui_input_t *in)
{
    if (!in) return;
    in->buf[0] = '\0';
    in->len    = 0;
}

/* -------------------------------------------------------------------------
 * Scene tree
 * ---------------------------------------------------------------------- */

gui_element_t *gui_root = NULL;

gui_element_t *gui_element_create(gui_element_type_t type,
                                  uint24_t x, uint8_t y)
{
    gui_element_t *e = (gui_element_t *)mem_request(sizeof(gui_element_t));
    if (!e) return NULL;

    memset(e, 0, sizeof(*e));
    e->type    = type;
    e->x       = x;
    e->y       = y;
    e->visible = true;
    e->dirty   = true;
    return e;
}

void gui_element_add_child(gui_element_t *parent, gui_element_t *child)
{
    if (!parent || !child) return;

    if (!parent->first_child) {
        parent->first_child = child;
        return;
    }
    /* Walk to last sibling. */
    gui_element_t *s = parent->first_child;
    while (s->next_sibling) s = s->next_sibling;
    s->next_sibling = child;
}

/* ---- per-type draw helpers (receive absolute screen coords) ---- */

/* Returns the absolute content origin for an element's children. */
static void elem_content_origin(const gui_element_t *e,
                                uint24_t abs_x, uint8_t abs_y,
                                uint24_t *cx, uint8_t *cy)
{
    if (e->type == GUI_ELEM_WINDOW) {
        *cx = abs_x + e->x + GUI_BORDER_W;
        *cy = (uint8_t)(abs_y + e->y + GUI_BORDER_W + GUI_TITLEBAR_H);
    } else {
        *cx = abs_x + e->x;
        *cy = (uint8_t)(abs_y + e->y);
    }
}

static void draw_window(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    uint24_t x = ax + e->x;
    uint8_t  y = (uint8_t)(ay + e->y);
    uint24_t w = e->data.window.width;
    uint8_t  h = e->data.window.height;

    /* Border */
    gfx_SetColor(GUI_COLOR_BORDER);
    gfx_FillRectangle((int)x, y, w, GUI_BORDER_W);
    gfx_FillRectangle((int)x, y + h - GUI_BORDER_W, w, GUI_BORDER_W);
    gfx_FillRectangle((int)x, y, GUI_BORDER_W, h);
    gfx_FillRectangle((int)(x + w - GUI_BORDER_W), y, GUI_BORDER_W, h);

    /* Title bar */
    gfx_SetColor(GUI_COLOR_TITLEBAR);
    gfx_FillRectangle((int)x, y, w, GUI_TITLEBAR_H + GUI_BORDER_W);
    gfx_SetTextFGColor(GUI_COLOR_TITLE_FG);
    gfx_SetTextBGColor(GUI_COLOR_TITLEBAR);
    gfx_PrintStringXY(e->data.window.title, (int)(x + GUI_BORDER_W + 2), (int)(y + 1));

    /* X button */
    gfx_PrintStringXY("X", (int)(x + w - 10 + 2), (int)(y + 1));

    /* Content area background */
    uint24_t cx = x + GUI_BORDER_W;
    uint8_t  cy = (uint8_t)(y + GUI_BORDER_W + GUI_TITLEBAR_H);
    uint24_t cw = w - 2u * GUI_BORDER_W;
    uint8_t  ch = (uint8_t)(h - GUI_BORDER_W - GUI_TITLEBAR_H - GUI_BORDER_W);
    gfx_SetColor(GUI_COLOR_BG);
    gfx_FillRectangle((int)cx, cy, cw, ch);
}

static void draw_string(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    const char *text = e->data.string.text;
    if (!text || !*text) return;

    gfx_SetTextFGColor(e->data.string.color);
    gfx_SetTextBGColor(GUI_COLOR_BG);

    /* Wrap width: use max_width if set, else full screen width from x. */
    uint24_t ox       = ax + e->x;
    uint8_t  oy       = (uint8_t)(ay + e->y);
    uint24_t wrap_px  = e->data.string.max_width ? e->data.string.max_width
                                                  : (uint24_t)(320 - ox);
    uint8_t  line_h   = 8;  /* gfx default font height */

    /* Word-wrap loop: fit as many words as possible per row. */
    char     row[64];
    size_t   row_len = 0;
    const char *p    = text;

    row[0] = '\0';

    while (*p) {
        /* Find next word boundary. */
        size_t word_len = 0;
        while (p[word_len] && p[word_len] != ' ' && p[word_len] != '\n')
            word_len++;

        /* Hard newline — flush current row and advance. */
        if (*p == '\n') {
            gfx_PrintStringXY(row, (int)ox, oy);
            oy = (uint8_t)(oy + line_h);
            row[0] = '\0'; row_len = 0;
            p++;
            continue;
        }

        if (word_len == 0) { p++; continue; }
        if (word_len >= sizeof(row)) word_len = sizeof(row) - 1;

        /* Build candidate row with the new word appended. */
        char candidate[64];
        if (row_len == 0)
            snprintf(candidate, sizeof(candidate), "%.*s", (int)word_len, p);
        else
            snprintf(candidate, sizeof(candidate), "%s %.*s", row, (int)word_len, p);

        if (gfx_GetStringWidth(candidate) <= wrap_px) {
            /* Word fits — keep it. */
            strncpy(row, candidate, sizeof(row) - 1);
            row[sizeof(row) - 1] = '\0';
            row_len = strlen(row);
            p += word_len;
        } else if (row_len > 0) {
            /* Flush row, retry word on next line. */
            gfx_PrintStringXY(row, (int)ox, oy);
            oy = (uint8_t)(oy + line_h);
            row[0] = '\0'; row_len = 0;
            /* don't advance p — retry same word */
        } else {
            /* Single word wider than wrap_px — hard break at wrap_px. */
            size_t fit = 0;
            unsigned w = 0;
            while (fit < word_len) {
                unsigned cw = gfx_GetCharWidth(p[fit]);
                if (w + cw > wrap_px) break;
                w += cw; fit++;
            }
            if (!fit) fit = 1;
            snprintf(row, sizeof(row), "%.*s", (int)fit, p);
            gfx_PrintStringXY(row, (int)ox, oy);
            oy = (uint8_t)(oy + line_h);
            row[0] = '\0'; row_len = 0;
            p += fit;
            continue;
        }

        if (*p == ' ') p++;
    }

    if (row_len > 0)
        gfx_PrintStringXY(row, (int)ox, oy);
}

static void draw_input(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    if (!e->data.input.input) return;
    gfx_SetTextFGColor(e->data.input.color);
    gfx_SetTextBGColor(GUI_COLOR_BG);
    gfx_PrintStringXY(e->data.input.input->buf,
                      (int)(ax + e->x), (int)(ay + e->y));
}

static void draw_rect(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    gfx_SetColor(e->data.rect.color);
    gfx_FillRectangle((int)(ax + e->x), (int)(ay + e->y),
                      e->data.rect.width, e->data.rect.height);
}

static void draw_sprite(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    if (!e->data.sprite.sprite) return;
    gfx_Sprite(e->data.sprite.sprite,
               (int)(ax + e->x), (int)(ay + e->y));
}

static void draw_button(const gui_element_t *e, uint24_t ax, uint8_t ay)
{
    uint8_t bg = e->data.button.focused ? GUI_COLOR_BTN_ACTIVE : GUI_COLOR_BTN_BG;
    gfx_SetColor(bg);
    gfx_FillRectangle((int)(ax + e->x), (int)(ay + e->y),
                      e->data.button.width, e->data.button.height);
    gfx_SetTextFGColor(GUI_COLOR_BTN_FG);
    gfx_SetTextBGColor(bg);
    gfx_PrintStringXY(e->data.button.label,
                      (int)(ax + e->x + 2), (int)(ay + e->y + 1));
}

/* ---- recursive update ---- */

void gui_element_update(gui_element_t *elem, uint24_t abs_x, uint8_t abs_y)
{
    if (!elem || !elem->visible) return;

    if (elem->dirty) {
        switch (elem->type) {
        case GUI_ELEM_WINDOW: draw_window(elem, abs_x, abs_y); break;
        case GUI_ELEM_STRING: draw_string(elem, abs_x, abs_y); break;
        case GUI_ELEM_INPUT:  draw_input(elem,  abs_x, abs_y); break;
        case GUI_ELEM_RECT:   draw_rect(elem,   abs_x, abs_y); break;
        case GUI_ELEM_SPRITE: draw_sprite(elem, abs_x, abs_y); break;
        case GUI_ELEM_BUTTON: draw_button(elem, abs_x, abs_y); break;
        }
        elem->dirty = false;
    }

    /* Propagate to children using this element's content origin. */
    uint24_t cx; uint8_t cy;
    elem_content_origin(elem, abs_x, abs_y, &cx, &cy);

    gui_element_t *child = elem->first_child;
    while (child) {
        gui_element_update(child, cx, cy);
        child = child->next_sibling;
    }
}

void gui_element_invalidate(gui_element_t *elem)
{
    if (!elem) return;
    elem->dirty = true;
    gui_element_t *child = elem->first_child;
    while (child) {
        gui_element_invalidate(child);
        child = child->next_sibling;
    }
}

void gui_element_press(gui_element_t *elem)
{
    if (!elem || elem->type != GUI_ELEM_BUTTON) return;
    if (elem->data.button.on_press)
        elem->data.button.on_press(elem, elem->data.button.userdata);
}

void gui_element_destroy(gui_element_t *elem)
{
    if (!elem) return;
    /* Depth-first: destroy children before self. */
    gui_element_t *child = elem->first_child;
    while (child) {
        gui_element_t *next = child->next_sibling;
        gui_element_destroy(child);
        child = next;
    }
    mem_release(elem);
}

/* -------------------------------------------------------------------------
 * Root screen
 * ---------------------------------------------------------------------- */

bool gui_init(void)
{
    gui_root = gui_element_create(GUI_ELEM_WINDOW, 0, 0);
    if (!gui_root) return false;

    gui_root->data.window.width  = 320;
    gui_root->data.window.height = 240;
    snprintf(gui_root->data.window.title,
             sizeof(gui_root->data.window.title), "Expanse");

    gui_element_update(gui_root, 0, 0);
    return true;
}

void gui_render(void)
{
    gui_element_update(gui_root, 0, 0);
}

void gui_cleanup(void)
{
    gui_element_destroy(gui_root);
    gui_root = NULL;
}
