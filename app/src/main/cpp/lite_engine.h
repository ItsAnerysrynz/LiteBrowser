#ifndef LITE_ENGINE_H
#define LITE_ENGINE_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
    LITE_DISPLAY_INLINE = 0,
    LITE_DISPLAY_BLOCK = 1,
    LITE_DISPLAY_NONE = 2,
    LITE_DISPLAY_INLINE_BLOCK = 3,
    LITE_DISPLAY_FLEX = 4,
    LITE_DISPLAY_GRID = 5
} LiteDisplay;
typedef enum { LITE_FLOAT_NONE = 0, LITE_FLOAT_LEFT = 1, LITE_FLOAT_RIGHT = 2 } LiteFloat;
typedef enum {
    LITE_POSITION_STATIC = 0,
    LITE_POSITION_RELATIVE = 1,
    LITE_POSITION_ABSOLUTE = 2,
    LITE_POSITION_FIXED = 3
} LitePosition;

typedef struct Node Node;
typedef struct LiteEvent LiteEvent;
typedef void (*LiteEventCallback)(LiteEvent *event, void *userdata);
typedef struct LiteEventListener LiteEventListener;

struct LiteEvent {
    const char *type;
    Node *target;
    Node *current_target;
    void *detail;
    int bubbles;
    int cancelable;
    int default_prevented;
    int propagation_stopped;
    int immediate_stopped;
    int phase; /* 1=capture, 2=target, 3=bubble */
};
struct LiteEventListener {
    char *type;
    LiteEventCallback callback;
    void *userdata;
    unsigned capture : 1;
    unsigned once : 1;
    unsigned removed : 1;
    LiteEventListener *next;
};

typedef struct LiteAttr {
    char *name;
    char *value;
    struct LiteAttr *next;
} LiteAttr;

struct Node {
    char *tag, *text, *id, *cls, *style, *src, *alt, *custom_properties;
    LiteAttr *attributes;
    LiteEventListener *listeners;
    unsigned dispatch_depth;
    struct Node *parent, *first, *last, *next;
    int display_none, display, float_mode, position;
    int flex_direction, flex_wrap, justify_content, align_items, align_self, align_content;
    int flex_grow, flex_shrink, flex_basis, order; /* flex-basis: -1 means auto */
    int gap, row_gap, column_gap, grid_cols, grid_rows, grid_tracks[12], grid_fr[12],
        grid_row_tracks[12], grid_row_fr[12];
    int grid_column_start, grid_column_span, grid_row_start, grid_row_span, justify_items;
    int grid_auto_flow, grid_auto_cols, grid_auto_rows;
    int width_percent, min_width_percent, max_width_percent, box_sizing;
    int min_height, max_height, overflow; /* 0 visible, 1 hidden, 2 scroll, 3 auto */
    uint32_t color, background, border_color;
    uint32_t gradient_start, gradient_end;
    int has_gradient, gradient_angle;
    int translate_x, translate_y, scale_x, scale_y;
    int font_size, font_weight, text_align;
    int margin, margin_top, margin_right, margin_bottom, margin_left;
    int padding, padding_top, padding_right, padding_bottom, padding_left;
    int border_width, border_radius, opacity; /* opacity: 0..100 */
    int outline_width, outline_offset;
    uint32_t outline_color;
    int shadow_x, shadow_y, shadow_blur;
    uint32_t shadow_color;
    int offset_top, offset_right, offset_bottom, offset_left;
    int has_top, has_right, has_bottom, has_left;
    int line_height, letter_spacing, z_index, visibility, text_transform, font_italic, white_space;
    char *font_family, *font_variation;
    int width, height, min_width, max_width;
    int intrinsic_width, intrinsic_height;
    int x, y, w, h, content_x, content_y, content_w, content_h;
};

Node *dom_parse(const char *html);
void dom_free(Node *root);
Node *dom_create_element(const char *tag);
Node *dom_create_text_node(const char *text);
int dom_append_child(Node *parent, Node *child);
int dom_remove_child(Node *parent, Node *child);
Node *dom_get_element_by_id(Node *root, const char *id);
Node *dom_query_selector(Node *root, const char *selector);
size_t dom_query_selector_all(Node *root, const char *selector, Node **out, size_t capacity);
const char *dom_get_attribute(const Node *node, const char *name);
int dom_set_attribute(Node *node, const char *name, const char *value);
int dom_remove_attribute(Node *node, const char *name);
char *dom_text_content(const Node *node);
char *dom_serialize(const Node *node);
int dom_set_text_content(Node *node, const char *text);
int dom_add_event_listener(Node *node, const char *type, LiteEventCallback callback, void *userdata,
                           int capture, int once);
int dom_remove_event_listener(Node *node, const char *type, LiteEventCallback callback,
                              void *userdata, int capture);
int dom_dispatch_event(Node *target, LiteEvent *event);
void lite_event_prevent_default(LiteEvent *event);
void lite_event_stop_propagation(LiteEvent *event);
void lite_event_stop_immediate_propagation(LiteEvent *event);
void dom_remove_all_event_listeners(Node *node);

void css_apply(Node *root, int viewport_width);
void css_set_color_scheme(int dark);
int css_matches_selector(Node *node, const char *selector);
void layout_tree(Node *root, int viewport_width);
void render_bitmap(Node *root, uint32_t *pixels, int width, int height);
void render_bitmap_stride(Node *root, uint32_t *pixels, int width, int height, int stride);
void lite_set_native_text_overlay(int enabled);
int lite_js_bind_dom(void *quickjs_context, Node *root);
#endif
