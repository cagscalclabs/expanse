#ifndef GUI_H
#define GUI_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include <graphx.h>

/* -------------------------------------------------------------------------
 * Async string input
 * ---------------------------------------------------------------------- */

#define GUI_INPUT_MAX   88

typedef enum {
    GUI_INPUT_MODE_LOWER = 0,
    GUI_INPUT_MODE_UPPER,
    GUI_INPUT_MODE_NUMERIC,
    GUI_INPUT_MODE_COUNT
} gui_input_mode_t;

typedef struct {
    char             buf[GUI_INPUT_MAX];
    uint8_t          len;
    gui_input_mode_t mode;
    bool             upper_once;
} gui_input_t;

char gui_key_to_char(uint8_t key, gui_input_mode_t mode);
void gui_input_init(gui_input_t *in);
bool gui_input_handle_key(gui_input_t *in, uint8_t key);
void gui_input_clear(gui_input_t *in);

/* -------------------------------------------------------------------------
 * Scene tree
 *
 * Every visible object is a gui_element_t.  Elements form an n-ary tree
 * via first_child / next_sibling pointers.  Each element's x/y is relative
 * to its parent's content origin (for windows: below the title bar, inside
 * the border; for all other types: the parent's own origin).
 *
 * gui_element_update() redraws an element and recurses into all children.
 * It never touches the parent — partial redraws are achieved by updating
 * only the subtree that changed.
 * ---------------------------------------------------------------------- */

typedef enum {
    GUI_ELEM_WINDOW,
    GUI_ELEM_STRING,  /* multiline, word-wrapped text; points to caller-owned buffer */
    GUI_ELEM_INPUT,
    GUI_ELEM_RECT,
    GUI_ELEM_SPRITE,
    GUI_ELEM_BUTTON,
} gui_element_type_t;

/* Forward declaration so the button callback can reference the type. */
typedef struct gui_element gui_element_t;

/* Palette indices. */
#define GUI_COLOR_BG          0xFF  /* white  */
#define GUI_COLOR_FG          0x00  /* black  */
#define GUI_COLOR_BORDER      0x00
#define GUI_COLOR_TITLEBAR    0x00
#define GUI_COLOR_TITLE_FG    0xFF
#define GUI_COLOR_BTN_BG      0x00
#define GUI_COLOR_BTN_FG      0xFF
#define GUI_COLOR_BTN_ACTIVE  0xE0  /* red highlight when focused */

#define GUI_TITLEBAR_H  10
#define GUI_BORDER_W     1
#define GUI_TITLE_MAX   24
#define GUI_BTN_MAX     24

struct gui_element {
    gui_element_type_t type;

    /* Position relative to parent's content origin. */
    uint24_t x;
    uint8_t  y;

    bool     visible;
    bool     dirty;   /* true → needs redraw on next gui_element_update */

    /* Tree links — owned by the tree, not individually freed. */
    gui_element_t *first_child;
    gui_element_t *next_sibling;

    union {
        struct {
            uint24_t width;
            uint8_t  height;
            char     title[GUI_TITLE_MAX];
        } window;

        struct {
            const char *text;   /* caller-owned, may be updated freely between redraws */
            uint8_t     color;
            uint24_t    max_width;  /* wrap width in pixels; 0 = inherit from parent window */
        } string;

        struct {
            gui_input_t *input;   /* caller owns the gui_input_t */
            uint8_t      color;
        } input;

        struct {
            uint24_t width;
            uint8_t  height;
            uint8_t  color;
        } rect;

        struct {
            const gfx_sprite_t *sprite;
        } sprite;

        struct {
            char     label[GUI_BTN_MAX];
            uint8_t  width;
            uint8_t  height;
            bool     focused;
            void   (*on_press)(gui_element_t *btn, void *userdata);
            void    *userdata;
        } button;
    } data;
};

/* Allocate and initialise an element of the given type at (x, y) relative
 * to its future parent.  Returns NULL if mem_request fails.
 * After creation, fill in type-specific fields via elem->data.<type>, then
 * attach to the tree with gui_element_add_child(). */
gui_element_t *gui_element_create(gui_element_type_t type,
                                  uint24_t x, uint8_t y);

/* Append child as the last child of parent. */
void gui_element_add_child(gui_element_t *parent, gui_element_t *child);

/* Redraw elem (if dirty and visible) then recurse into all children.
 * abs_x / abs_y are the screen-space origin of the parent's content area;
 * callers at the root level pass 0, 0. */
void gui_element_update(gui_element_t *elem, uint24_t abs_x, uint8_t abs_y);

/* Mark elem and all its children dirty so the next update fully redraws. */
void gui_element_invalidate(gui_element_t *elem);

/* Fire the on_press callback if elem is a focused button. */
void gui_element_press(gui_element_t *elem);

/* Free elem and every node in its subtree via mem_release.
 * Caller must remove the pointer from the parent's child list first. */
void gui_element_destroy(gui_element_t *elem);

/* -------------------------------------------------------------------------
 * Root screen
 *
 * The root is a full-screen window that is always visible.  All other
 * windows and UI elements are children of it (or children of its children).
 * ---------------------------------------------------------------------- */

/* Must be called once at startup after gfx_Begin().  Allocates the root
 * element (320×240, title "Expanse") and performs the first draw. */
bool gui_init(void);

/* Update the entire scene tree.  Call once per main-loop iteration. */
void gui_render(void);

/* Destroy the scene tree and release all memory. */
void gui_cleanup(void);

/* The root element — valid after gui_init() succeeds. */
extern gui_element_t *gui_root;

#endif
