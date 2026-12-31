#include "lite_engine.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int block_tag(const char *t) {
    static const char *tags[] = {
        "html",     "body",  "div",     "p",       "h1",         "h2",      "h3",
        "h4",       "h5",    "h6",      "section", "article",    "header",  "footer",
        "main",     "ul",    "ol",      "li",      "blockquote", "pre",     "form",
        "nav",      "aside", "address", "figure",  "figcaption", "details", "summary",
        "fieldset", "table", "tr",      "td",      "th"};
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++)
        if (!strcasecmp(t, tags[i]))
            return 1;
    return 0;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int utf8_width_cp(unsigned int cp, int fs) {
    int base = fs * 3 / 5;
    if (base < 5)
        base = 5;
    if (cp == ' ' || cp == 'i' || cp == 'l' || cp == 'I' || cp == '!' || cp == '.' || cp == ',' ||
        cp == ':' || cp == ';' || cp == '|' || cp == '\'')
        return base / 2 > 2 ? base / 2 : 3;
    if (cp == 'm' || cp == 'w' || cp == 'M' || cp == 'W' || cp == '@' || cp == '%')
        return base + base / 2;
    if (cp >= 0x2e80)
        return fs; /* CJK and full-width fallback */
    if (cp >= 0x300 && cp <= 0x36f)
        return 0;
    return base;
}
static int text_width(const char *s, int fs) {
    int line = 0, max = 0;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        unsigned int cp;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xe0) == 0xc0 && p[1]) {
            cp = ((p[0] & 31) << 6) | (p[1] & 63);
            p += 2;
        } else if ((*p & 0xf0) == 0xe0 && p[1] && p[2]) {
            cp = ((p[0] & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
            p += 3;
        } else if ((*p & 0xf8) == 0xf0 && p[1] && p[2] && p[3]) {
            cp = ((p[0] & 7) << 18) | ((p[1] & 63) << 12) | ((p[2] & 63) << 6) | (p[3] & 63);
            p += 4;
        } else {
            cp = '?';
            p++;
        }
        if (cp == '\n') {
            if (line > max)
                max = line;
            line = 0;
        } else
            line += utf8_width_cp(cp, fs);
    }
    if (line > max)
        max = line;
    return max;
}
static int text_height(const char *s, int fs, int maxw) {
    int lines = 1, line = 0;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        unsigned int cp;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xe0) == 0xc0 && p[1]) {
            cp = ((p[0] & 31) << 6) | (p[1] & 63);
            p += 2;
        } else if ((*p & 0xf0) == 0xe0 && p[1] && p[2]) {
            cp = ((p[0] & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
            p += 3;
        } else if ((*p & 0xf8) == 0xf0 && p[1] && p[2] && p[3]) {
            cp = ((p[0] & 7) << 18) | ((p[1] & 63) << 12) | ((p[2] & 63) << 6) | (p[3] & 63);
            p += 4;
        } else {
            cp = '?';
            p++;
        }
        if (cp == '\n') {
            lines++;
            line = 0;
            continue;
        }
        int adv = utf8_width_cp(cp, fs);
        if (line > 0 && line + adv > maxw) {
            lines++;
            line = adv;
        } else
            line += adv;
    }
    return lines * (fs + fs / 3 + 3);
}
static int layout(Node *n, int x, int y, int avail);
static int displayed_child(const Node *c) {
    return !c->display_none && c->display != LITE_DISPLAY_NONE;
}
static int visible_child(const Node *c) {
    return displayed_child(c) && c->position != LITE_POSITION_ABSOLUTE &&
           c->position != LITE_POSITION_FIXED;
}

static int intrinsic_width(Node *n) {
    if (!n)
        return 0;
    if (!strcmp(n->tag, "#text"))
        return text_width(n->text, n->font_size);
    int best = 0, total = 0;
    for (Node *c = n->first; c; c = c->next)
        if (visible_child(c)) {
            int w = intrinsic_width(c);
            if (block_tag(c->tag)) {
                if (w > best)
                    best = w;
            } else
                total += w;
        }
    if (total > best)
        best = total;
    return best + n->padding_left + n->padding_right + 2 * n->border_width + n->margin_left +
           n->margin_right;
}
static int layout_flex_line(Node *n, Node **items, int *bases, int count, int innerx, int cy,
                            int innerw) {
    if (!n || !items || !bases || count <= 0)
        return 0;
    int gap = n->column_gap, total = 0, sizes[512];
    for (int i = 0; i < count; i++) {
        sizes[i] = bases[i];
        total += sizes[i];
    }
    int gaps = gap * (count - 1), free = innerw - total - gaps;
    if (free > 0) {
        int grow = 0;
        for (int i = 0; i < count; i++)
            grow += items[i]->flex_grow;
        if (grow > 0) {
            int used = 0;
            for (int i = 0; i < count; i++) {
                int add = free * items[i]->flex_grow / grow;
                sizes[i] += add;
                used += add;
            }
            for (int i = 0; used < free && i < count; i++)
                if (items[i]->flex_grow) {
                    sizes[i]++;
                    used++;
                }
        }
    } else if (free < 0) {
        int weight = 0;
        for (int i = 0; i < count; i++)
            weight += items[i]->flex_shrink * bases[i];
        int deficit = -free;
        if (weight > 0) {
            int removed = 0;
            for (int i = 0; i < count; i++) {
                int sub = deficit * items[i]->flex_shrink * bases[i] / weight;
                if (sub > sizes[i] - 1)
                    sub = sizes[i] - 1;
                sizes[i] -= sub;
                removed += sub;
            }
            for (int i = count - 1; removed < deficit && i >= 0; i--)
                if (items[i]->flex_shrink && sizes[i] > 1) {
                    sizes[i]--;
                    removed++;
                }
        }
    }
    total = 0;
    for (int i = 0; i < count; i++)
        total += sizes[i];
    free = innerw - total - gaps;
    if (free < 0)
        free = 0;
    int offset = n->justify_content == 1   ? free / 2
             : n->justify_content == 2 ? free
             : n->justify_content == 5 ? free / (count + 1)
             : n->justify_content == 4 && count > 0 ? free / (count * 2)
                                                    : 0;
    int between = gap;
    if (n->justify_content == 3 && count > 1)
        between += free / (count - 1);
    else if (n->justify_content == 4)
        between += free / count;
    int xx = innerx + offset, maxh = 0;
    for (int i = 0; i < count; i++) {
        Node *c = items[i];
        layout(c, xx, cy, sizes[i]);
        if (c->h > maxh)
            maxh = c->h;
        xx += sizes[i] + between;
    }
    for (int i = 0; i < count; i++) {
        Node *c = items[i];
        int align = c->align_self ? c->align_self : n->align_items;
        if (align == 1)
            c->y = cy + (maxh - c->h) / 2;
        else if (align == 2)
            c->y = cy + maxh - c->h;
        else if (align == 3 && c->h < maxh)
            c->h = maxh;
    }
    return maxh;
}
static int layout_flex(Node *n, int innerx, int cy, int innerw) {
    int col = n->flex_direction == 1 || n->flex_direction == 3,
        reverse = n->flex_direction == 2 || n->flex_direction == 3,
        gap = col ? n->row_gap : n->column_gap;
    Node *items[512];
    int bases[512], count = 0;
    for (Node *c = n->first; c && count < 512; c = c->next)
        if (visible_child(c)) {
            int basis = c->flex_basis >= 0     ? c->flex_basis
                        : c->width > 0         ? c->width
                        : c->width_percent > 0 ? innerw * c->width_percent / 100
                                               : intrinsic_width(c);
            if (basis < 1)
                basis = 1;
            items[count] = c;
            bases[count] = basis;
            count++;
        }
    if (!count)
        return 0;
    if (reverse) {
        for (int i = 0; i < count / 2; i++) {
            Node *t = items[i];
            items[i] = items[count - 1 - i];
            items[count - 1 - i] = t;
        }
    }
    if (col) {
        int yy = cy;
        for (int i = 0; i < count; i++) {
            Node *c = items[i];
            int h = layout(c, innerx, yy, innerw);
            yy += h + (i + 1 < count ? gap : 0);
        }
        return yy - cy;
    }
    int totalh = 0, start = 0;
    while (start < count) {
        int end = start, used = 0;
        while (end < count) {
            int next = bases[end] + (end > start ? n->column_gap : 0);
            if (n->flex_wrap && end > start && used + next > innerw)
                break;
            used += next;
            end++;
        }
        if (end <= start)
            end = start + 1;
        int lineh = layout_flex_line(n, items + start, bases + start, end - start, innerx,
                                     cy + totalh, innerw);
        totalh += lineh;
        start = end;
        if (start < count)
            totalh += n->row_gap;
    }
    return totalh;
}
static int layout_grid(Node *n, int innerx, int cy, int innerw) {
    int cols = n->grid_cols > 0        ? n->grid_cols
               : n->grid_auto_cols > 0 ? innerw / (n->grid_auto_cols + n->column_gap)
                                       : 2;
    cols = clampi(cols, 1, 12);
    int frsum = 0, fixed = 0;
    for (int i = 0; i < cols; i++) {
        frsum += n->grid_fr[i];
        if (!n->grid_fr[i])
            fixed += n->grid_tracks[i];
    }
    int remaining = innerw - fixed - n->column_gap * (cols - 1);
    if (remaining < 0)
        remaining = 0;
    int tracks[12];
    for (int i = 0; i < cols; i++) {
        tracks[i] = n->grid_fr[i] ? (frsum ? remaining * n->grid_fr[i] / frsum : remaining / cols)
                                  : n->grid_tracks[i];
        if (tracks[i] < 1)
            tracks[i] = 1;
    }
    Node *items[512];
    int count = 0;
    for (Node *c = n->first; c && count < 512; c = c->next)
        if (visible_child(c))
            items[count++] = c;
    if (!count)
        return 0;
    int rows = (count + cols - 1) / cols, rowh[512] = {0};
    for (int r = 0; r < rows; r++)
        for (int col = 0; col < cols; col++) {
            int idx = n->grid_auto_flow ? col * rows + r : r * cols + col;
            if (idx >= count)
                continue;
            Node *c = items[idx];
            layout(c, innerx, cy, tracks[col]);
            c->w = tracks[col];
            if (c->h > rowh[r])
                rowh[r] = c->h;
        }
    int yy = cy;
    for (int r = 0; r < rows; r++) {
        int xx = innerx;
        for (int col = 0; col < cols; col++) {
            int idx = n->grid_auto_flow ? col * rows + r : r * cols + col;
            if (idx < count) {
                items[idx]->x = xx;
                items[idx]->y = yy;
            }
            xx += tracks[col] + n->column_gap;
        }
        yy += rowh[r] + (r + 1 < rows ? n->row_gap : 0);
    }
    return yy - cy;
}
static int layout(Node *n, int x, int y, int avail) {
    if (!displayed_child(n)) {
        n->x = x;
        n->y = y;
        n->w = n->h = 0;
        return 0;
    }
    int ml = n->margin_left, mr = n->margin_right, mt = n->margin_top, mb = n->margin_bottom;
    int pl = n->padding_left, pr = n->padding_right, pt = n->padding_top, pb = n->padding_bottom,
        b = n->border_width;
    int extras = pl + pr + 2 * b;
    n->x = x + ml;
    n->y = y + mt;
    int outer_width = avail - ml - mr;
    if (outer_width < 1)
        outer_width = 1;
    int specified =
        n->width > 0 ? n->width : (n->width_percent > 0 ? avail * n->width_percent / 100 : 0);
    if (specified > 0) {
        n->w = n->box_sizing ? specified : specified + extras;
    } else
        n->w = outer_width;
    if (n->min_width_percent > 0)
        n->w =
            n->w < avail * n->min_width_percent / 100 ? avail * n->min_width_percent / 100 : n->w;
    if (n->max_width_percent > 0)
        n->w =
            n->w > avail * n->max_width_percent / 100 ? avail * n->max_width_percent / 100 : n->w;
    if (n->min_width > 0) {
        int minw = n->box_sizing ? n->min_width : n->min_width + extras;
        if (n->w < minw)
            n->w = minw;
    }
    if (n->max_width > 0) {
        int maxw = n->box_sizing ? n->max_width : n->max_width + extras;
        if (n->w > maxw)
            n->w = maxw;
    }
    if (n->w < 1)
        n->w = 1;
    int contentw = n->w - extras;
    if (contentw < 1)
        contentw = 1;
    if (!strcmp(n->tag, "#text")) {
        int natural = text_width(n->text, n->font_size);
        if (n->letter_spacing) {
            int chars = 0;
            for (const unsigned char *q = (const unsigned char *)(n->text ? n->text : ""); *q; q++)
                if ((*q & 0xc0) != 0x80)
                    chars++;
            natural += chars * n->letter_spacing;
        }
        int nowrap = n->parent && n->parent->white_space;
        n->w = nowrap ? natural : clampi(natural, 1, avail);
        n->h = text_height(n->text, n->font_size, n->w);
        if (n->line_height > 0) {
            int base = n->font_size + n->font_size / 3 + 3;
            int lines = base > 0 ? (n->h + base - 1) / base : 1;
            n->h = lines * n->line_height;
        }
        if (n->parent && n->parent->text_align) {
            int only_text = n->parent->first == n && n->parent->last == n;
            if (only_text) {
                if (n->parent->text_align == 1)
                    n->x = n->parent->content_x + (n->parent->content_w - n->w) / 2;
                else if (n->parent->text_align == 2)
                    n->x = n->parent->content_x + n->parent->content_w - n->w;
            }
        }
        return n->h + mt + mb;
    }
    n->content_x = n->x + b + pl;
    n->content_y = n->y + b + pt;
    n->content_w = contentw;
    int content_h = 0;
    if (n->display == LITE_DISPLAY_FLEX)
        content_h = layout_flex(n, n->content_x, n->content_y, contentw);
    else if (n->display == LITE_DISPLAY_GRID)
        content_h = layout_grid(n, n->content_x, n->content_y, contentw);
    else {
        int inline_x = n->content_x, line_h = 0;
        for (Node *c = n->first; c; c = c->next) {
            if (!visible_child(c))
                continue;
            int isblock = block_tag(c->tag) || c->display == LITE_DISPLAY_BLOCK ||
                          c->display == LITE_DISPLAY_FLEX || c->display == LITE_DISPLAY_GRID;
            if (isblock) {
                if (line_h) {
                    content_h += line_h;
                    line_h = 0;
                    inline_x = n->content_x;
                }
                int ch = layout(c, n->content_x, n->content_y + content_h, contentw);
                content_h += ch;
            } else {
                int remaining = n->content_x + contentw - inline_x;
                if (remaining < 1 && !n->white_space) {
                    content_h += line_h;
                    line_h = 0;
                    inline_x = n->content_x;
                    remaining = contentw;
                }
                layout(c, inline_x, n->content_y + content_h, remaining > 0 ? remaining : contentw);
                if (c->w > remaining && inline_x > n->content_x && !n->white_space) {
                    content_h += line_h;
                    line_h = 0;
                    inline_x = n->content_x;
                    layout(c, inline_x, n->content_y + content_h, contentw);
                }
                inline_x += c->w;
                if (c->h > line_h)
                    line_h = c->h;
            }
        }
        content_h += line_h;
    }
    n->content_h = content_h;
    int natural_h = content_h + pt + pb + 2 * b;
    int css_h =
        n->height > 0 ? (n->box_sizing ? n->height : n->height + pt + pb + 2 * b) : natural_h;
    if (n->min_height > 0) {
        int mh = n->box_sizing ? n->min_height : n->min_height + pt + pb + 2 * b;
        if (css_h < mh)
            css_h = mh;
    }
    if (n->max_height > 0) {
        int mh = n->box_sizing ? n->max_height : n->max_height + pt + pb + 2 * b;
        if (css_h > mh)
            css_h = mh;
    }
    if (css_h < n->font_size + pt + pb + 2 * b)
        css_h = n->font_size + pt + pb + 2 * b;
    n->h = css_h + mt + mb;
    /* Absolutely/fixed positioned children are removed from normal flow and
       laid out against the containing block after its content box is known. */
    for (Node *c = n->first; c; c = c->next)
        if (!c->display_none && c->display != LITE_DISPLAY_NONE &&
            (c->position == LITE_POSITION_ABSOLUTE || c->position == LITE_POSITION_FIXED)) {
            layout(c, n->content_x, n->content_y, n->content_w);
            if (c->has_left)
                c->x = n->content_x + c->offset_left;
            else if (c->has_right)
                c->x = n->content_x + n->content_w - c->offset_right - c->w;
            if (c->has_top)
                c->y = n->content_y + c->offset_top;
            else if (c->has_bottom)
                c->y = n->content_y + n->content_h - c->offset_bottom - c->h;
        }
    if (n->position == LITE_POSITION_RELATIVE) {
        if (n->has_left)
            n->x += n->offset_left;
        else if (n->has_right)
            n->x -= n->offset_right;
        if (n->has_top)
            n->y += n->offset_top;
        else if (n->has_bottom)
            n->y -= n->offset_bottom;
    }
    n->x += n->translate_x;
    n->y += n->translate_y;
    if (n->scale_x != 100) {
        int nw = n->w * n->scale_x / 100;
        n->x -= (nw - n->w) / 2;
        n->w = nw;
    }
    if (n->scale_y != 100) {
        int nh = n->h * n->scale_y / 100;
        n->y -= (nh - n->h) / 2;
        n->h = nh;
    }
    return n->h;
}
void layout_tree(Node *root, int viewport_width) {
    if (root && viewport_width > 0)
        layout(root, 0, 0, viewport_width);
}
