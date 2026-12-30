#ifndef LITE_ENGINE_H
#define LITE_ENGINE_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
    LITE_DISPLAY_INLINE = 0, LITE_DISPLAY_BLOCK = 1,
    LITE_DISPLAY_NONE = 2, LITE_DISPLAY_INLINE_BLOCK = 3
} LiteDisplay;
typedef enum { LITE_FLOAT_NONE=0, LITE_FLOAT_LEFT=1, LITE_FLOAT_RIGHT=2 } LiteFloat;
typedef enum { LITE_POSITION_STATIC=0, LITE_POSITION_RELATIVE=1,
               LITE_POSITION_ABSOLUTE=2, LITE_POSITION_FIXED=3 } LitePosition;

typedef struct Node {
    char *tag, *text, *id, *cls, *style, *src, *alt;
    struct Node *parent, *first, *last, *next;
    int display_none, display, float_mode, position;
    uint32_t color, background, border_color;
    int font_size, font_weight, text_align;
    int margin, margin_top, margin_right, margin_bottom, margin_left;
    int padding, padding_top, padding_right, padding_bottom, padding_left;
    int border_width, width, height, min_width, max_width;
    int x,y,w,h, content_x, content_y, content_w, content_h;
} Node;

Node *dom_parse(const char *html);
void dom_free(Node *root);
void css_apply(Node *root);
void layout_tree(Node *root, int viewport_width);
void render_bitmap(Node *root, uint32_t *pixels, int width, int height);
#endif
