#include "lite_engine.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local int clip_x0, clip_y0, clip_x1, clip_y1;
static _Thread_local int render_stride;
static _Thread_local int native_text_overlay = 0;

void lite_set_native_text_overlay(int enabled) { native_text_overlay = enabled; }

static inline int min_i(int a, int b) { return a < b ? a : b; }
static inline int max_i(int a, int b) { return a > b ? a : b; }

static inline void blend_pixel(uint32_t *dst, uint32_t c) {
    unsigned a = c >> 24;
    if (!a)
        return;
    if (a == 255) {
        *dst = c;
        return;
    }
    uint32_t old = *dst;
    unsigned ia = 255 - a;
    unsigned r = (((c >> 16) & 255) * a + ((old >> 16) & 255) * ia) / 255;
    unsigned g = (((c >> 8) & 255) * a + ((old >> 8) & 255) * ia) / 255;
    unsigned b = ((c & 255) * a + (old & 255) * ia) / 255;
    *dst = 0xff000000u | (r << 16) | (g << 8) | b;
}

static inline void rect(uint32_t *p, int W, int H, int x, int y, int w, int h, uint32_t c) {
    if (!(c >> 24) || w <= 0 || h <= 0)
        return;
    int x2 = min_i(x + w, min_i(clip_x1, W));
    int y2 = min_i(y + h, min_i(clip_y1, H));
    x = max_i(x, max_i(clip_x0, 0));
    y = max_i(y, max_i(clip_y0, 0));
    for (int j = y; j < y2; j++) {
        uint32_t *row = p + (size_t)j * render_stride;
        for (int i = x; i < x2; i++)
            row[i] = c;
    }
}

static void blend_rect(uint32_t *p, int W, int H, int x, int y, int w, int h, uint32_t c) {
    unsigned a = c >> 24;
    if (a == 255) {
        rect(p, W, H, x, y, w, h, c);
        return;
    }
    if (!a || w <= 0 || h <= 0)
        return;
    int x2 = min_i(x + w, min_i(clip_x1, W));
    int y2 = min_i(y + h, min_i(clip_y1, H));
    x = max_i(x, max_i(clip_x0, 0));
    y = max_i(y, max_i(clip_y0, 0));
    for (int j = y; j < y2; j++) {
        uint32_t *row = p + (size_t)j * render_stride;
        for (int i = x; i < x2; i++)
            blend_pixel(&row[i], c);
    }
}

static inline uint32_t with_opacity(uint32_t color, int opacity) {
    if (opacity < 0)
        opacity = 0;
    if (opacity > 100)
        opacity = 100;
    unsigned a = (color >> 24) * ((unsigned)opacity) / 100u;
    return (color & 0x00ffffffu) | (a << 24);
}

static inline int rounded_inside(int px, int py, int x, int y, int w, int h, int radius) {
    if (w <= 0 || h <= 0 || px < x || py < y || px >= x + w || py >= y + h)
        return 0;
    if (radius <= 0)
        return 1;
    int maxr = (w < h ? w : h) / 2;
    if (radius > maxr)
        radius = maxr;
    int cx = px < x + radius ? x + radius - 1 : px >= x + w - radius ? x + w - radius : px;
    int cy = py < y + radius ? y + radius - 1 : py >= y + h - radius ? y + h - radius : py;
    if (cx == px || cy == py)
        return 1;
    int dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= radius * radius;
}

static void rounded_rect(uint32_t *p, int W, int H, int x, int y, int w, int h, int radius,
                         uint32_t color) {
    unsigned a = color >> 24;
    if (!a || w <= 0 || h <= 0)
        return;
    if (radius <= 0) {
        blend_rect(p, W, H, x, y, w, h, color);
        return;
    }
    int x0 = max_i(x, max_i(clip_x0, 0));
    int y0 = max_i(y, max_i(clip_y0, 0));
    int x1 = min_i(x + w, min_i(clip_x1, W));
    int y1 = min_i(y + h, min_i(clip_y1, H));
    int maxr = (w < h ? w : h) / 2;
    if (radius > maxr)
        radius = maxr;
    int r2 = radius * radius;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = p + (size_t)yy * render_stride;
        int cy = yy < y + radius ? y + radius - 1 : yy >= y + h - radius ? y + h - radius : yy;
        int dy = yy - cy;
        if (dy == 0) {
            if (a == 255) {
                for (int xx = x0; xx < x1; xx++)
                    row[xx] = color;
            } else {
                for (int xx = x0; xx < x1; xx++)
                    blend_pixel(&row[xx], color);
            }
        } else {
            int dy2 = dy * dy;
            for (int xx = x0; xx < x1; xx++) {
                int cx = xx < x + radius        ? x + radius - 1
                         : xx >= x + w - radius ? x + w - radius
                                                : xx;
                int dx = xx - cx;
                if (dx == 0 || dx * dx + dy2 <= r2)
                    blend_pixel(&row[xx], color);
            }
        }
    }
}

static const unsigned char font[36][5] = {
    {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36}, {0x3e, 0x41, 0x41, 0x41, 0x22},
    {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41}, {0x7f, 0x09, 0x09, 0x09, 0x01},
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f}, {0x00, 0x41, 0x7f, 0x41, 0x00},
    {0x20, 0x40, 0x41, 0x3f, 0x01}, {0x7f, 0x08, 0x14, 0x22, 0x41}, {0x7f, 0x40, 0x40, 0x40, 0x40},
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f}, {0x3e, 0x41, 0x41, 0x41, 0x3e},
    {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x3e, 0x41, 0x51, 0x21, 0x5e}, {0x7f, 0x09, 0x19, 0x29, 0x46},
    {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01}, {0x3f, 0x40, 0x40, 0x40, 0x3f},
    {0x1f, 0x20, 0x40, 0x20, 0x1f}, {0x3f, 0x40, 0x38, 0x40, 0x3f}, {0x63, 0x14, 0x08, 0x14, 0x63},
    {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}, {0x3e, 0x51, 0x49, 0x45, 0x3e},
    {0x00, 0x42, 0x7f, 0x40, 0x00}, {0x62, 0x51, 0x49, 0x49, 0x46}, {0x22, 0x49, 0x49, 0x49, 0x36},
    {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x2f, 0x49, 0x49, 0x49, 0x31}, {0x3e, 0x49, 0x49, 0x49, 0x32},
    {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36}, {0x26, 0x49, 0x49, 0x49, 0x3e}};

static int utf8_next(const unsigned char **s) {
    const unsigned char *p = *s;
    int cp;
    if (*p < 0x80) {
        cp = *p;
        *s = p + 1;
        return cp;
    }
    if ((*p & 0xe0) == 0xc0 && p[1]) {
        cp = ((p[0] & 31) << 6) | (p[1] & 63);
        *s = p + 2;
        return cp;
    }
    if ((*p & 0xf0) == 0xe0 && p[1] && p[2]) {
        cp = ((p[0] & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
        *s = p + 3;
        return cp;
    }
    if ((*p & 0xf8) == 0xf0 && p[1] && p[2] && p[3]) {
        cp = ((p[0] & 7) << 18) | ((p[1] & 63) << 12) | ((p[2] & 63) << 6) | (p[3] & 63);
        *s = p + 4;
        return cp;
    }
    *s = p + 1;
    return '?';
}

static void glyph(uint32_t *p, int W, int H, int x, int y, int cp, uint32_t color, int scale) {
    if (cp >= 'a' && cp <= 'z')
        cp -= 32;
    int idx = cp >= 'A' && cp <= 'Z' ? cp - 'A' : cp >= '0' && cp <= '9' ? 26 + cp - '0' : -1;
    static const unsigned char dot[5] = {0, 0x60, 0x60, 0, 0},
                               comma[5] = {0, 0x60, 0x60, 0x20, 0x40};
    static const unsigned char colon[5] = {0, 0x36, 0x36, 0, 0},
                               semi[5] = {0, 0x36, 0x36, 0x20, 0x40};
    static const unsigned char bang[5] = {0, 0, 0x5f, 0, 0},
                               question[5] = {0x02, 0x01, 0x51, 0x09, 0x06};
    static const unsigned char dash[5] = {0x08, 0x08, 0x08, 0x08, 0x08},
                               under[5] = {0x40, 0x40, 0x40, 0x40, 0x40};
    static const unsigned char slash[5] = {0x20, 0x10, 0x08, 0x04, 0x02},
                               lpar[5] = {0, 0x1c, 0x22, 0x41, 0};
    static const unsigned char rpar[5] = {0, 0x41, 0x22, 0x1c, 0},
                               plus[5] = {0x08, 0x08, 0x3e, 0x08, 0x08};
    static const unsigned char equal[5] = {0x14, 0x14, 0x14, 0x14, 0x14};
    const unsigned char *shape = idx >= 0 ? font[idx] : NULL;
    if (!shape) {
        switch (cp) {
        case ' ':
        case '\t':
            return;
        case '.':
            shape = dot;
            break;
        case ',':
            shape = comma;
            break;
        case ':':
            shape = colon;
            break;
        case ';':
            shape = semi;
            break;
        case '!':
            shape = bang;
            break;
        case '?':
            shape = question;
            break;
        case '-':
            shape = dash;
            break;
        case '_':
            shape = under;
            break;
        case '/':
            shape = slash;
            break;
        case '(':
            shape = lpar;
            break;
        case ')':
            shape = rpar;
            break;
        case '+':
            shape = plus;
            break;
        case '=':
            shape = equal;
            break;
        default:
            blend_rect(p, W, H, x, y, 4 * scale, 6 * scale, color);
            return;
        }
    }
    for (int col = 0; col < 5; col++)
        for (int row = 0; row < 7; row++)
            if (shape[col] & (1 << row))
                blend_rect(p, W, H, x + col * scale, y + row * scale, scale, scale, color);
}

static void text(uint32_t *p, int W, int H, int x, int y, int maxx, const char *s, uint32_t color,
                 int fs, int weight, int line_height, int letter_spacing) {
    int scale = fs >= 25   ? 3
                : fs >= 17 ? 2
                           : 1,
        cw = 6 * scale, lh = line_height > 0 ? line_height : 9 * scale, start = x;
    const unsigned char *q = (const unsigned char *)(s ? s : "");
    while (*q) {
        int cp = utf8_next(&q);
        if (cp == '\r')
            continue;
        int advance = cw;
        if (cp == 'i' || cp == 'l' || cp == 'I' || cp == '!' || cp == '.' || cp == ',' ||
            cp == ':' || cp == ';' || cp == ' ' || cp == '\'' || cp == '|')
            advance = (3 * scale > cw / 2 ? 3 * scale : cw / 2);
        else if (cp == 'm' || cp == 'w' || cp == 'M' || cp == 'W' || cp == '@' || cp == '%')
            advance = cw + 2 * scale;
        else if (cp >= 0x2e80)
            advance = fs;
        if (cp == '\n' || (x + advance > maxx && x > start)) {
            y += lh;
            x = start;
            if (cp == '\n')
                continue;
        }
        glyph(p, W, H, x, y, cp, color, scale);
        if (weight >= 600)
            glyph(p, W, H, x + 1, y, cp, color, scale);
        x += advance + letter_spacing;
        if (y > H)
            break;
    }
}

static void gradient_rect(uint32_t *p, int W, int H, int x, int y, int w, int h, uint32_t a,
                          uint32_t b, int angle, int radius) {
    if (w <= 0 || h <= 0)
        return;
    int ox = x, oy = y;
    int x0 = max_i(x, max_i(clip_x0, 0));
    int y0 = max_i(y, max_i(clip_y0, 0));
    int x2 = min_i(x + w, min_i(clip_x1, W));
    int y2 = min_i(y + h, min_i(clip_y1, H));
    double rad = (double)angle * 3.14159265358979323846 / 180.0;
    double vx = sin(rad), vy = -cos(rad);
    double hw = w / 2.0, hh = h / 2.0;
    double cx = ox + hw, cy = oy + hh;
    double p0 = -hw * vx - hh * vy, p1 = hw * vx - hh * vy;
    double p2 = -hw * vx + hh * vy, p3 = hw * vx + hh * vy;
    double lo = fmin(fmin(p0, p1), fmin(p2, p3));
    double hi = fmax(fmax(p0, p1), fmax(p2, p3));
    double inv = (hi - lo > 0.0001) ? 255.0 / (hi - lo) : 0.0;
    unsigned aa = (a >> 24) & 255, ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    unsigned ba = (b >> 24) & 255, br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    for (int yy = y0; yy < y2; yy++) {
        uint32_t *row = p + (size_t)yy * render_stride;
        double py = (yy + 0.5 - cy) * vy;
        for (int xx = x0; xx < x2; xx++) {
            if (radius > 0 && !rounded_inside(xx, yy, ox, oy, w, h, radius))
                continue;
            int t = (int)(((xx + 0.5 - cx) * vx + py - lo) * inv);
            if (t < 0)
                t = 0;
            else if (t > 255)
                t = 255;
            unsigned it = 255 - t;
            uint32_t c = (((aa * it + ba * t) / 255) << 24) | (((ar * it + br * t) / 255) << 16) |
                         (((ag * it + bg * t) / 255) << 8) | ((ab * it + bb * t) / 255);
            blend_pixel(&row[xx], c);
        }
    }
}

static int child_z_compare(const void *a, const void *b) {
    const Node *x = *(const Node *const *)a;
    const Node *y = *(const Node *const *)b;
    if (x->z_index != y->z_index)
        return (x->z_index < y->z_index) ? -1 : 1;
    return 0;
}

static void paint(Node *n, uint32_t *p, int W, int H, int inherited_opacity) {
    size_t count = 0;
    for (Node *c = n->first; c; c = c->next)
        count++;
    if (!count)
        return;

    Node *stack_buf[64];
    Node **list = count <= 64 ? stack_buf : (Node **)malloc(count * sizeof(Node *));
    if (!list)
        return;

    int needs_sort = 0, idx = 0;
    for (Node *c = n->first; c; c = c->next) {
        if (c->z_index != 0)
            needs_sort = 1;
        list[idx++] = c;
    }
    if (needs_sort && count > 1)
        qsort(list, count, sizeof(Node *), child_z_compare);

    for (size_t i = 0; i < count; i++) {
        Node *c = list[i];
        if (c->display_none || c->display == LITE_DISPLAY_NONE)
            continue;
        int opacity = inherited_opacity * c->opacity / 100;
        int radius = c->border_radius > 0 ? c->border_radius : 0;
        if (c->visibility) {
            if (c->shadow_blur > 0 || c->shadow_x || c->shadow_y) {
                int blur = min_i(c->shadow_blur, 16);
                int layers = blur > 0 ? (blur > 4 ? 4 : blur) : 1;
                int step = blur > 0 ? (blur / layers > 0 ? blur / layers : 1) : 0;
                for (int k = layers; k >= 1; k--) {
                    int spread = k * step;
                    uint32_t shadow = with_opacity(c->shadow_color,
                                                   opacity * (layers - k + 1) / (layers * 2 + 1));
                    rounded_rect(p, W, H, c->x + c->shadow_x - spread, c->y + c->shadow_y - spread,
                                 c->w + spread * 2, c->h + spread * 2, radius + spread, shadow);
                }
            }
            if (c->outline_width > 0) {
                int gap = c->outline_offset;
                int thickness = c->outline_width;
                int ox = c->x - gap - thickness;
                int oy = c->y - gap - thickness;
                int ow = c->w + 2 * (gap + thickness);
                int oh = c->h + 2 * (gap + thickness);
                uint32_t outline = with_opacity(c->outline_color ? c->outline_color : 0xff000000u, opacity);
                rounded_rect(p, W, H, ox, oy, ow, thickness, radius + gap + thickness, outline);
                rounded_rect(p, W, H, ox, oy + oh - thickness, ow, thickness, radius + gap + thickness, outline);
                rounded_rect(p, W, H, ox, oy + thickness, thickness, oh - 2 * thickness, radius + gap + thickness, outline);
                rounded_rect(p, W, H, ox + ow - thickness, oy + thickness, thickness, oh - 2 * thickness, radius + gap + thickness, outline);
            }
            if (c->border_width > 0)
                rounded_rect(p, W, H, c->x, c->y, c->w, c->h, radius,
                             with_opacity(c->border_color, opacity));
            int inset = c->border_width > 0 ? c->border_width : 0;
            int bx = c->x + inset, by = c->y + inset, bw = c->w - 2 * inset, bh = c->h - 2 * inset;
            int inner_radius = radius - inset > 0 ? radius - inset : 0;
            if (c->has_gradient)
                gradient_rect(p, W, H, bx, by, bw, bh, with_opacity(c->gradient_start, opacity),
                              with_opacity(c->gradient_end, opacity), c->gradient_angle,
                              inner_radius);
            else if (c->background >> 24)
                rounded_rect(p, W, H, bx, by, bw, bh, inner_radius,
                             with_opacity(c->background, opacity));

            if (!strcmp(c->tag, "#text") && !native_text_overlay) {
                uint32_t color = with_opacity(c->color, opacity);
                int lh = c->line_height > 0 ? c->line_height
                                            : (c->font_size >= 25   ? 27
                                               : c->font_size >= 17 ? 18
                                                                    : 9);
                text(p, W, H, c->x + 3, c->y + 2, c->x + c->w - 3, c->text, color, c->font_size,
                     c->font_weight, lh, c->letter_spacing);
            }
        }
        int ox0 = clip_x0, oy0 = clip_y0, ox1 = clip_x1, oy1 = clip_y1;
        if (c->overflow != 0) {
            int left = c->x + c->border_width;
            int top = c->y + c->border_width;
            int right = c->x + c->w - c->border_width;
            int bottom = c->y + c->h - c->margin_top - c->margin_bottom - c->border_width;
            clip_x0 = max_i(clip_x0, left);
            clip_y0 = max_i(clip_y0, top);
            clip_x1 = min_i(clip_x1, right);
            clip_y1 = min_i(clip_y1, bottom);
        }
        if (clip_x1 > clip_x0 && clip_y1 > clip_y0)
            paint(c, p, W, H, opacity);
        clip_x0 = ox0;
        clip_y0 = oy0;
        clip_x1 = ox1;
        clip_y1 = oy1;
    }
    if (list != stack_buf)
        free(list);
}

void render_bitmap_stride(Node *root, uint32_t *pixels, int width, int height, int stride) {
    if (!root || !pixels || width <= 0 || height <= 0 || stride < width)
        return;
    render_stride = stride;
    for (int y = 0; y < height; y++) {
        memset(pixels + (size_t)y * stride, 0xff, (size_t)width * sizeof(uint32_t));
    }
    clip_x0 = 0;
    clip_y0 = 0;
    clip_x1 = width;
    clip_y1 = height;
    paint(root, pixels, width, height, 100);
}

void render_bitmap(Node *root, uint32_t *pixels, int width, int height) {
    render_bitmap_stride(root, pixels, width, height, width);
}
