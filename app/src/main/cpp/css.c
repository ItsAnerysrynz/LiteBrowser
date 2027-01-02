#include "lite_engine.h"
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct Rule {
    char *selector, *declarations;
    int specificity, order;
    struct Rule *next;
} Rule;
typedef struct PseudoRule {
    char *selector, *declarations;
    int after;
    struct PseudoRule *next;
} PseudoRule;
static Rule *rules;
static PseudoRule *pseudo_rules;
static int rule_order;
static int active_viewport_width = 360;
static pthread_mutex_t css_mutex = PTHREAD_MUTEX_INITIALIZER;
static int important_pass = 0;
static atomic_int system_dark_scheme = 0;
void css_set_color_scheme(int dark) { atomic_store(&system_dark_scheme, dark != 0); }

static char *trim(char *s) {
    while (isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = 0;
    return s;
}
static int cieq(const char *a, const char *b) {
    if (!a || !b)
        return 0;
    while (*a && *b)
        if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++))
            return 0;
    return *a == *b;
}
static char *dup_trim(const char *s, size_t n) {
    char *p = (char *)calloc(n + 1, 1);
    if (!p)
        return NULL;
    memcpy(p, s, n);
    char *t = trim(p);
    if (t != p)
        memmove(p, t, strlen(t) + 1);
    return p;
}
typedef struct {
    const char *p;
    int ok;
} MathParser;
static double math_sum(MathParser *m);
static void math_ws(MathParser *m) {
    while (isspace((unsigned char)*m->p))
        m->p++;
}
static double math_primary(MathParser *m) {
    math_ws(m);
    if (*m->p == '(') {
        m->p++;
        double x = math_sum(m);
        math_ws(m);
        if (*m->p == ')')
            m->p++;
        else
            m->ok = 0;
        return x;
    }
    if (isalpha((unsigned char)*m->p)) {
        char fn[16] = {0};
        int i = 0;
        while (isalpha((unsigned char)*m->p) && i < 15)
            fn[i++] = *m->p++;
        math_ws(m);
        if (*m->p != '(') {
            m->ok = 0;
            return 0;
        }
        m->p++;
        if (!strcasecmp(fn, "calc")) {
            double x = math_sum(m);
            math_ws(m);
            if (*m->p == ')')
                m->p++;
            else
                m->ok = 0;
            return x;
        }
        double a[3] = {0, 0, 0};
        int n = 0;
        while (n < 3) {
            a[n++] = math_sum(m);
            math_ws(m);
            if (*m->p == ',') {
                m->p++;
                continue;
            }
            break;
        }
        if (*m->p == ')')
            m->p++;
        else
            m->ok = 0;
        if (!strcasecmp(fn, "min"))
            return n == 2   ? (a[0] < a[1] ? a[0] : a[1])
                   : n == 3 ? fmin(a[0], fmin(a[1], a[2]))
                            : a[0];
        if (!strcasecmp(fn, "max"))
            return n == 2   ? (a[0] > a[1] ? a[0] : a[1])
                   : n == 3 ? fmax(a[0], fmax(a[1], a[2]))
                            : a[0];
        if (!strcasecmp(fn, "clamp") && n == 3)
            return fmax(a[0], fmin(a[1], a[2]));
        m->ok = 0;
        return 0;
    }
    char *e = NULL;
    double x = strtod(m->p, &e);
    if (e == m->p) {
        m->ok = 0;
        return 0;
    }
    m->p = e;
    if (!strncasecmp(m->p, "px", 2))
        m->p += 2;
    else if (!strncasecmp(m->p, "rem", 3) || !strncasecmp(m->p, "em", 2)) {
        if (!strncasecmp(m->p, "rem", 3))
            m->p += 3;
        else
            m->p += 2;
        x *= 16.0;
    } else if (!strncasecmp(m->p, "vw", 2)) {
        m->p += 2;
        x *= active_viewport_width / 100.0;
    } else if (!strncasecmp(m->p, "vh", 2)) {
        m->p += 2;
        x *= 800.0 / 100.0;
    } else if (*m->p == '%') {
        m->p++;
        x *= active_viewport_width / 100.0;
    }
    return x;
}
static double math_unary(MathParser *m) {
    math_ws(m);
    if (*m->p == '+') {
        m->p++;
        return math_unary(m);
    }
    if (*m->p == '-') {
        m->p++;
        return -math_unary(m);
    }
    return math_primary(m);
}
static double math_term(MathParser *m) {
    double x = math_unary(m);
    for (;;) {
        math_ws(m);
        char op = *m->p;
        if (op != '*' && op != '/')
            break;
        m->p++;
        double y = math_unary(m);
        if (op == '*')
            x *= y;
        else if (y != 0)
            x /= y;
        else
            m->ok = 0;
    }
    return x;
}
static double math_sum(MathParser *m) {
    double x = math_term(m);
    for (;;) {
        math_ws(m);
        char op = *m->p;
        if (op != '+' && op != '-')
            break;
        m->p++;
        double y = math_term(m);
        x = op == '+' ? x + y : x - y;
    }
    return x;
}
static int parse_length(const char *v, int fallback) {
    if (!v)
        return fallback;
    while (isspace((unsigned char)*v))
        v++;
    if (cieq(v, "auto") || cieq(v, "normal") || cieq(v, "inherit") || cieq(v, "none") ||
        cieq(v, "max-content") || cieq(v, "min-content"))
        return fallback;
    MathParser m = {v, 1};
    double x = math_sum(&m);
    math_ws(&m);
    while (*m.p == ')')
        m.p++;
    math_ws(&m);
    if (*m.p == ';')
        m.p++;
    if (!m.ok || m.p == v || *m.p)
        return fallback;
    if (x > 32767)
        x = 32767;
    if (x < -32768)
        x = -32768;
    return (int)(x >= 0 ? x + 0.5 : x - 0.5);
}

static void parse_grid_track(const char *token, int *minimum, int *fraction) {
    if (!token || !minimum || !fraction) return;
    const char *m = strstr(token, "minmax(");
    if (m) {
        const char *comma = strchr(m, ',');
        const char *close = strrchr(m, ')');
        if (comma && close && close > comma) {
            char low[48] = {0}, high[48] = {0};
            size_t a = (size_t)(comma - (m + 7));
            size_t b = (size_t)(close - comma - 1);
            if (a >= sizeof(low)) a = sizeof(low) - 1;
            if (b >= sizeof(high)) b = sizeof(high) - 1;
            memcpy(low, m + 7, a);
            memcpy(high, comma + 1, b);
            *minimum = parse_length(low, 0);
            *fraction = strstr(high, "fr") ? (atoi(high) > 0 ? atoi(high) : 1) : 0;
            if (!*fraction) *minimum = parse_length(high, *minimum);
            return;
        }
    }
    *minimum = parse_length(token, 0);
    *fraction = strstr(token, "fr") ? (atoi(token) > 0 ? atoi(token) : 1) : 0;
}

static int parse_length_token(const char *v, int fallback) {
    char token[96];
    size_t n = 0;
    while (v && v[n] && v[n] != ',' && v[n] != ')' && !isspace((unsigned char)v[n]) &&
           n < sizeof(token) - 1) {
        token[n] = v[n];
        n++;
    }
    token[n] = 0;
    return n ? parse_length(token, fallback) : fallback;
}

static int parse_percent(const char *v) {
    char *e = NULL;
    double d = strtod(v, &e);
    while (e && isspace((unsigned char)*e))
        e++;
    return (e && *e == '%') ? (int)d : -1;
}

static uint32_t parse_color(const char *v, uint32_t old);
static uint32_t parse_gradient_color(const char *v, uint32_t fallback) {
    while (*v && isspace((unsigned char)*v))
        v++;
    return parse_color(v, fallback);
}
static void parse_gradient(Node *n, const char *v) {
    const char *g = strstr(v, "linear-gradient(");
    if (!g)
        return;
    g += 16;
    const char *end = strrchr(g, ')');
    if (!end)
        return;
    char buf[512];
    size_t len = (size_t)(end - g);
    if (len >= sizeof(buf))
        len = sizeof(buf) - 1;
    memcpy(buf, g, len);
    buf[len] = 0;
    int depth = 0;
    char *first_comma = NULL;
    for (char *p = buf; *p; p++) {
        if (*p == '(')
            depth++;
        else if (*p == ')' && depth)
            depth--;
        else if (*p == ',' && depth == 0) {
            first_comma = p;
            break;
        }
    }
    if (!first_comma)
        return;
    *first_comma = 0;
    char *angle = trim(buf);
    n->gradient_angle = 180;
    if (strstr(angle, "deg")) {
        n->gradient_angle = (int)strtod(angle, NULL);
    } else if (strstr(angle, "to right"))
        n->gradient_angle = 90;
    else if (strstr(angle, "to left"))
        n->gradient_angle = 270;
    else if (strstr(angle, "to top"))
        n->gradient_angle = 0;
    else if (strstr(angle, "to bottom"))
        n->gradient_angle = 180;
    char *stops = first_comma + 1, *parts[16] = {0};
    int count = 0;
    depth = 0;
    char *start = stops;
    for (char *p = stops;; p++) {
        if (*p == '(')
            depth++;
        else if (*p == ')' && depth)
            depth--;
        if ((*p == ',' && depth == 0) || !*p) {
            if (count < 16) {
                if (*p)
                    *p = 0;
                parts[count++] = trim(start);
            }
            if (!*p)
                break;
            start = p + 1;
        }
    }
    if (!count)
        return;
    n->gradient_start = parse_gradient_color(parts[0], 0xffeeeeeeu);
    n->gradient_end = parse_gradient_color(parts[count - 1], 0xff333333u);
    n->has_gradient = 1;
}

static uint32_t parse_color(const char *v, uint32_t old) {
    if (!v)
        return old;
    while (isspace((unsigned char)*v))
        v++;
    if (cieq(v, "transparent"))
        return 0;
    struct Named {
        const char *name;
        uint32_t color;
    };
    static const struct Named names[] = {
        {"black", 0xff000000u},        {"white", 0xffffffffu},  {"red", 0xffff0000u},
        {"blue", 0xff0000ffu},         {"green", 0xff008000u},  {"gray", 0xff808080u},
        {"grey", 0xff808080u},         {"yellow", 0xffffff00u}, {"navy", 0xff000080u},
        {"purple", 0xff800080u},       {"silver", 0xffc0c0c0u}, {"orange", 0xffffa500u},
        {"tomato", 0xffff6347u},       {"coral", 0xffff7f50u},  {"pink", 0xffffc0cbu},
        {"rebeccapurple", 0xff663399u}};
    if (cieq(v, "currentcolor"))
        return old;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (cieq(v, names[i].name))
            return names[i].color;
    if (*v == '#') {
        unsigned long n = strtoul(v + 1, NULL, 16);
        size_t l = strcspn(v + 1, " \t\r\n,)");
        if (l == 3) {
            unsigned r = (n >> 8) & 15, g = (n >> 4) & 15, b = n & 15;
            return 0xff000000u | (r * 17u << 16) | (g * 17u << 8) | (b * 17u);
        }
        if (l == 4) {
            unsigned r = (n >> 12) & 15, g = (n >> 8) & 15, b = (n >> 4) & 15, a = n & 15;
            return (a * 17u << 24) | (r * 17u << 16) | (g * 17u << 8) | (b * 17u);
        }
        if (l == 6)
            return 0xff000000u | (uint32_t)n;
        if (l == 8)
            return (uint32_t)(((n & 255u) << 24) | ((n >> 24) & 255u) << 16 |
                              ((n >> 16) & 255u) << 8 | ((n >> 8) & 255u));
    }
    if (!strncasecmp(v, "rgb(", 4) || !strncasecmp(v, "rgba(", 5)) {
        const char *p = strchr(v, '(');
        if (!p)
            return old;
        p++;
        double c[4] = {0, 0, 0, 1};
        int count = 0;
        while (*p && *p != ')' && count < 4) {
            while (isspace((unsigned char)*p) || *p == ',')
                p++;
            if (*p == ')' || !*p)
                break;
            char *e = NULL;
            c[count] = strtod(p, &e);
            if (e == p)
                break;
            if (*e == '%')
                c[count] = c[count] * 2.55;
            p = e;
            if (*p == '%')
                p++;
            count++;
            while (*p && *p != ',' && *p != ')')
                p++;
        }
        if (count >= 3) {
            unsigned r = (unsigned)(c[0] < 0 ? 0 : c[0] > 255 ? 255 : c[0]);
            unsigned g = (unsigned)(c[1] < 0 ? 0 : c[1] > 255 ? 255 : c[1]);
            unsigned b = (unsigned)(c[2] < 0 ? 0 : c[2] > 255 ? 255 : c[2]);
            unsigned a = (unsigned)(c[3] < 0 ? 0 : c[3] > 1 ? 255 : c[3] * 255);
            return (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return old;
}

static void set_box(int *all, int *top, int *right, int *bottom, int *left, const char *v) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", v);
    char *tok[4] = {0};
    int n = 0;
    char *save = NULL;
    for (char *p = strtok_r(buf, " \t\r\n", &save); p && n < 4;
         p = strtok_r(NULL, " \t\r\n", &save))
        tok[n++] = p;
    if (!n)
        return;
    int a = parse_length(tok[0], 0), b = n > 1 ? parse_length(tok[1], a) : a;
    int c = n > 2 ? parse_length(tok[2], a) : a, d = n > 3 ? parse_length(tok[3], b) : b;
    *all = a;
    *top = a;
    *right = b;
    *bottom = c;
    *left = d;
}
static void declaration(Node *n, char *k, char *v) {
    k = trim(k);
    v = trim(v);
    if (k[0] == '-' && k[1] == '-') {
        size_t old = n->custom_properties ? strlen(n->custom_properties) : 0,
               add = strlen(k) + strlen(v) + 2;
        char *buf = (char *)realloc(n->custom_properties, old + add + 1);
        if (buf) {
            n->custom_properties = buf;
            snprintf(buf + old, add + 1, "%s:%s;", k, v);
        }
        return;
    }
    if (cieq(k, "display")) {
        if (cieq(v, "none")) {
            n->display_none = 1;
            n->display = LITE_DISPLAY_NONE;
        } else if (cieq(v, "flex") || cieq(v, "inline-flex")) {
            n->display_none = 0;
            n->display = LITE_DISPLAY_FLEX;
        } else if (cieq(v, "grid") || cieq(v, "inline-grid")) {
            n->display_none = 0;
            n->display = LITE_DISPLAY_GRID;
        } else if (cieq(v, "block")) {
            n->display_none = 0;
            n->display = LITE_DISPLAY_BLOCK;
        } else if (cieq(v, "inline-block")) {
            n->display_none = 0;
            n->display = LITE_DISPLAY_INLINE_BLOCK;
        } else if (cieq(v, "inline")) {
            n->display_none = 0;
            n->display = LITE_DISPLAY_INLINE;
        }
    } else if (cieq(k, "color"))
        n->color = parse_color(v, n->color);
    else if (cieq(k, "background-color"))
        n->background = parse_color(v, n->background);
    else if (cieq(k, "background") || cieq(k, "background-image")) {
        if (strstr(v, "linear-gradient("))
            parse_gradient(n, v);
        else if (cieq(k, "background"))
            n->background = parse_color(v, n->background);
    } else if (cieq(k, "outline")) {
        if (cieq(v, "none") || cieq(v, "0")) {
            n->outline_width = 0;
        } else {
            char copy[160];
            snprintf(copy, sizeof(copy), "%s", v);
            char *save = NULL;
            for (char *part = strtok_r(copy, " \t", &save); part; part = strtok_r(NULL, " \t", &save)) {
                if (strstr(part, "px") || isdigit((unsigned char)part[0]))
                    n->outline_width = parse_length(part, n->outline_width);
                else if (part[0] == '#' || !strncasecmp(part, "rgb", 3) || isalpha((unsigned char)part[0]))
                    n->outline_color = parse_color(part, n->outline_color ? n->outline_color : 0xff000000u);
            }
        }
    } else if (cieq(k, "outline-width"))
        n->outline_width = parse_length(v, n->outline_width);
    else if (cieq(k, "outline-color"))
        n->outline_color = parse_color(v, n->outline_color ? n->outline_color : 0xff000000u);
    else if (cieq(k, "outline-offset"))
        n->outline_offset = parse_length(v, n->outline_offset);
    else if (cieq(k, "border-color"))
        n->border_color = parse_color(v, n->border_color);
    else if (cieq(k, "border") || cieq(k, "border-width") || cieq(k, "border-top-width") ||
             cieq(k, "border-right-width") || cieq(k, "border-bottom-width") ||
             cieq(k, "border-left-width")) {
        char first[48] = {0};
        size_t z = 0;
        while (v[z] && !isspace((unsigned char)v[z]) && z < sizeof(first) - 1) {
            first[z] = v[z];
            z++;
        }
        n->border_width = parse_length(first, n->border_width);
        if (strstr(v, "red"))
            n->border_color = 0xffff0000u;
        else if (strstr(v, "blue"))
            n->border_color = 0xff0000ffu;
        else if (strstr(v, "black"))
            n->border_color = 0xff000000u;
        else if (strchr(v, '#') || strstr(v, "rgb"))
            n->border_color =
                parse_color(strchr(v, '#') ? strchr(v, '#') : strstr(v, "rgb"), n->border_color);
    } else if (cieq(k, "border-top-color") || cieq(k, "border-right-color") ||
               cieq(k, "border-bottom-color") || cieq(k, "border-left-color"))
        n->border_color = parse_color(v, n->border_color);
    else if (cieq(k, "border-radius")) {
        int radius = parse_length(v, n->border_radius);
        if (radius < 0)
            radius = 0;
        if (radius > 512)
            radius = 512;
        n->border_radius = radius;
    } else if (cieq(k, "opacity")) {
        double opacity = strtod(v, NULL);
        if (opacity < 0)
            opacity = 0;
        if (opacity > 1)
            opacity = 1;
        n->opacity = (int)(opacity * 100.0 + 0.5);
    } else if (cieq(k, "box-shadow")) {
        const char *p = v;
        int values[4] = {0, 0, 0, 0}, count = 0;
        while (*p) {
            while (isspace((unsigned char)*p))
                p++;
            if (!*p || *p == ',')
                break;
            const char *begin = p, *finish;
            if (!strncasecmp(p, "rgba(", 5) || !strncasecmp(p, "rgb(", 4)) {
                finish = strchr(p, ')');
                if (finish)
                    finish++;
                else
                    finish = p + strlen(p);
                p = finish;
            } else {
                while (*p && !isspace((unsigned char)*p) && *p != ',')
                    p++;
                finish = p;
            }
            char token[128] = {0};
            size_t z = (size_t)(finish - begin);
            if (z >= sizeof(token))
                z = sizeof(token) - 1;
            memcpy(token, begin, z);
            if (!strcasecmp(token, "inset"))
                continue;
            if (token[0] == '#' || !strncasecmp(token, "rgb(", 4) ||
                !strncasecmp(token, "rgba(", 5) || isalpha((unsigned char)token[0]))
                n->shadow_color = parse_color(token, n->shadow_color);
            else if (count < 4)
                values[count++] = parse_length(token, 0);
            if (*p == ',')
                break;
        }
        if (count >= 2) {
            n->shadow_x = values[0];
            n->shadow_y = values[1];
            n->shadow_blur = count >= 3 ? values[2] : 0;
            if (n->shadow_blur < 0)
                n->shadow_blur = 0;
            if (n->shadow_blur > 32)
                n->shadow_blur = 32;
        }
    } else if (cieq(k, "font-size"))
        n->font_size = parse_length(v, n->font_size);
    else if (cieq(k, "font-weight")) {
        int weight = cieq(v, "normal") ? 400 : cieq(v, "bold") ? 700 : atoi(v);
        if (weight < 100)
            weight = 400;
        if (weight > 900)
            weight = 900;
        n->font_weight = weight;
    } else if (cieq(k, "text-align"))
        n->text_align = cieq(v, "center") ? 1 : cieq(v, "right") ? 2 : cieq(v, "justify") ? 3 : 0;
    else if (cieq(k, "margin"))
        set_box(&n->margin, &n->margin_top, &n->margin_right, &n->margin_bottom, &n->margin_left,
                v);
    else if (cieq(k, "padding"))
        set_box(&n->padding, &n->padding_top, &n->padding_right, &n->padding_bottom,
                &n->padding_left, v);
    else if (cieq(k, "margin-top"))
        n->margin_top = parse_length(v, n->margin_top);
    else if (cieq(k, "margin-right"))
        n->margin_right = parse_length(v, n->margin_right);
    else if (cieq(k, "margin-bottom"))
        n->margin_bottom = parse_length(v, n->margin_bottom);
    else if (cieq(k, "margin-left"))
        n->margin_left = parse_length(v, n->margin_left);
    else if (cieq(k, "padding-top"))
        n->padding_top = parse_length(v, n->padding_top);
    else if (cieq(k, "padding-right"))
        n->padding_right = parse_length(v, n->padding_right);
    else if (cieq(k, "padding-bottom"))
        n->padding_bottom = parse_length(v, n->padding_bottom);
    else if (cieq(k, "padding-left"))
        n->padding_left = parse_length(v, n->padding_left);
    else if (cieq(k, "padding-inline")) {
        int a = parse_length(v, 0);
        n->padding_left = n->padding_right = a;
    } else if (cieq(k, "padding-block")) {
        int a = parse_length(v, 0);
        n->padding_top = n->padding_bottom = a;
    } else if (cieq(k, "padding-inline-start"))
        n->padding_left = parse_length(v, n->padding_left);
    else if (cieq(k, "padding-inline-end"))
        n->padding_right = parse_length(v, n->padding_right);
    else if (cieq(k, "padding-block-start"))
        n->padding_top = parse_length(v, n->padding_top);
    else if (cieq(k, "padding-block-end"))
        n->padding_bottom = parse_length(v, n->padding_bottom);
    else if (cieq(k, "margin-inline")) {
        int a = parse_length(v, 0);
        n->margin_left = n->margin_right = a;
    } else if (cieq(k, "margin-block")) {
        int a = parse_length(v, 0);
        n->margin_top = n->margin_bottom = a;
    } else if (cieq(k, "height"))
        n->height = parse_length(v, n->height);
    else if (cieq(k, "min-height"))
        n->min_height = parse_length(v, n->min_height);
    else if (cieq(k, "max-height"))
        n->max_height = parse_length(v, n->max_height);
    else if (cieq(k, "overflow") || cieq(k, "overflow-x") || cieq(k, "overflow-y"))
        n->overflow = cieq(v, "hidden") || cieq(v, "clip") ? 1
                      : cieq(v, "scroll")                  ? 2
                      : cieq(v, "auto")                    ? 3
                                                           : 0;
    else if (cieq(k, "float"))
        n->float_mode = cieq(v, "left")    ? LITE_FLOAT_LEFT
                        : cieq(v, "right") ? LITE_FLOAT_RIGHT
                                           : LITE_FLOAT_NONE;
    else if (cieq(k, "gap")) {
        n->gap = parse_length(v, n->gap);
        n->row_gap = n->column_gap = n->gap;
    } else if (cieq(k, "row-gap"))
        n->row_gap = parse_length(v, n->row_gap);
    else if (cieq(k, "column-gap"))
        n->column_gap = parse_length(v, n->column_gap);
    else if (cieq(k, "order"))
        n->order = atoi(v);
    else if (cieq(k, "flex-direction"))
        n->flex_direction = cieq(v, "column")           ? 1
                            : cieq(v, "row-reverse")    ? 2
                            : cieq(v, "column-reverse") ? 3
                                                        : 0;
    else if (cieq(k, "flex-grow"))
        n->flex_grow = atoi(v) < 0 ? 0 : atoi(v);
    else if (cieq(k, "flex-shrink"))
        n->flex_shrink = atoi(v) < 0 ? 0 : atoi(v);
    else if (cieq(k, "flex-basis")) {
        int pc = parse_percent(v);
        n->flex_basis = pc >= 0 ? -2 : parse_length(v, -1);
        if (pc >= 0)
            n->width_percent = pc;
    } else if (cieq(k, "flex")) {
        char fb[96];
        snprintf(fb, sizeof(fb), "%s", v);
        char *save = NULL, *tok = strtok_r(fb, " \t", &save);
        int vals[3] = {0, 1, -1}, i = 0;
        while (tok && i < 3) {
            if (strchr(tok, 'p') || strchr(tok, '%'))
                vals[2] = parse_length(tok, -1);
            else
                vals[i] = atoi(tok);
            tok = strtok_r(NULL, " \t", &save);
            i++;
        }
        n->flex_grow = vals[0] < 0 ? 0 : vals[0];
        n->flex_shrink = vals[1] < 0 ? 0 : vals[1];
        n->flex_basis = vals[2];
    } else if (cieq(k, "flex-wrap"))
        n->flex_wrap = cieq(v, "wrap") || cieq(v, "wrap-reverse");
    else if (cieq(k, "justify-content"))
        n->justify_content = cieq(v, "center")                       ? 1
                             : cieq(v, "flex-end") || cieq(v, "end") ? 2
                             : cieq(v, "space-between")              ? 3
                             : cieq(v, "space-around")               ? 4
                             : cieq(v, "space-evenly")               ? 5
                                                                     : 0;
    else if (cieq(k, "align-items"))
        n->align_items = cieq(v, "center")     ? 1
                         : cieq(v, "flex-end") ? 2
                         : cieq(v, "stretch")  ? 3
                                               : 0;
    else if (cieq(k, "align-self"))
        n->align_self = cieq(v, "center")                       ? 1
                        : cieq(v, "flex-end") || cieq(v, "end") ? 2
                        : cieq(v, "stretch")                    ? 3
                        : cieq(v, "baseline")                   ? 4
                                                                : 0;
    else if (cieq(k, "align-content"))
        n->align_content = cieq(v, "center")                       ? 1
                           : cieq(v, "flex-end") || cieq(v, "end") ? 2
                           : cieq(v, "space-between")              ? 3
                           : cieq(v, "space-around")               ? 4
                           : cieq(v, "stretch")                    ? 5
                                                                   : 0;
    else if (cieq(k, "justify-items"))
        n->justify_items = cieq(v, "center")                    ? 1
                           : cieq(v, "end") || cieq(v, "right") ? 2
                           : cieq(v, "stretch")                 ? 3
                                                                : 0;
    else if (cieq(k, "place-items")) {
        n->justify_items = cieq(v, "center") ? 1 : cieq(v, "end") ? 2 : cieq(v, "stretch") ? 3 : 0;
        n->align_items = n->justify_items;
    } else if (cieq(k, "grid-template-rows")) {
        n->grid_rows = 0;
        char b[256];
        snprintf(b, sizeof(b), "%s", v);
        char *save = NULL;
        for (char *t = strtok_r(b, " \t", &save); t && n->grid_rows < 12;
             t = strtok_r(NULL, " \t", &save)) {
            int i = n->grid_rows++;
            n->grid_row_tracks[i] = parse_length(t, 0);
            n->grid_row_fr[i] = strstr(t, "fr") ? (atoi(t) > 0 ? atoi(t) : 1) : 0;
        }
        if (strstr(v, "repeat(")) {
            const char *q = strstr(v, "repeat(") + 7;
            int count = atoi(q);
            const char *comma = strchr(q, ',');
            if (count > 0 && count <= 12 && comma) {
                const char *e = strchr(comma, ')');
                if (e) {
                    char track[32] = {0};
                    size_t l = (size_t)(e - comma - 1);
                    if (l > 31)
                        l = 31;
                    memcpy(track, comma + 1, l);
                    int val = parse_length(track, 0), fr = strstr(track, "fr") ? 1 : 0;
                    n->grid_rows = count;
                    for (int i = 0; i < count; i++) {
                        n->grid_row_tracks[i] = val;
                        n->grid_row_fr[i] = fr;
                    }
                }
            }
        }
    } else if (cieq(k, "grid-column")) {
        int a = atoi(v);
        const char *sp = strstr(v, "span");
        if (sp) {
            n->grid_column_span = atoi(sp + 4);
            if (n->grid_column_span < 1)
                n->grid_column_span = 1;
        } else if (a > 0)
            n->grid_column_start = a;
    } else if (cieq(k, "grid-row")) {
        int a = atoi(v);
        const char *sp = strstr(v, "span");
        if (sp) {
            n->grid_row_span = atoi(sp + 4);
            if (n->grid_row_span < 1)
                n->grid_row_span = 1;
        } else if (a > 0)
            n->grid_row_start = a;
    } else if (cieq(k, "grid-column-start")) {
        n->grid_column_start = atoi(v);
    } else if (cieq(k, "grid-column-end")) {
        int a = atoi(v);
        if (a < 0)
            a = 0;
        n->grid_column_span = a > n->grid_column_start ? a - n->grid_column_start : 1;
    } else if (cieq(k, "grid-row-start")) {
        n->grid_row_start = atoi(v);
    } else if (cieq(k, "grid-row-end")) {
        int a = atoi(v);
        if (a < 0)
            a = 0;
        n->grid_row_span = a > n->grid_row_start ? a - n->grid_row_start : 1;
    } else if (cieq(k, "grid-template-columns")) {
        n->grid_cols = 0;
        char b[256];
        snprintf(b, sizeof(b), "%s", v);
        if (strstr(v, "auto-fit") || strstr(v, "auto-fill")) {
            const char *m = strstr(v, "minmax(");
            if (m) {
                const char *comma = strchr(m, ',');
                if (comma) {
                    char low[48] = {0};
                    size_t len = (size_t)(comma - (m + 7));
                    if (len >= sizeof(low)) len = sizeof(low) - 1;
                    memcpy(low, m + 7, len);
                    n->grid_auto_cols = parse_length(low, 160);
                }
            }
            n->grid_cols = 0;
        } else if (strstr(v, "repeat(")) {
            const char *q = strstr(v, "repeat(") + 7;
            int count = atoi(q);
            const char *comma = strchr(q, ',');
            if (count > 0 && count <= 12 && comma) {
                const char *track = comma + 1;
                while (isspace((unsigned char)*track)) track++;
                const char *close = strrchr(track, ')');
                if (close) {
                    char token[96] = {0};
                    size_t len = (size_t)(close - track);
                    if (len >= sizeof(token)) len = sizeof(token) - 1;
                    memcpy(token, track, len);
                    int minimum = 0, fraction = 0;
                    parse_grid_track(token, &minimum, &fraction);
                    n->grid_cols = count;
                    for (int i = 0; i < count; i++) {
                        n->grid_tracks[i] = minimum;
                        n->grid_fr[i] = fraction;
                    }
                }
            }
        } else {
            char *save = NULL;
            for (char *t = strtok_r(b, " \t", &save); t && n->grid_cols < 12;
                 t = strtok_r(NULL, " \t", &save)) {
                int i = n->grid_cols++;
                parse_grid_track(t, &n->grid_tracks[i], &n->grid_fr[i]);
            }
        }
    } else if (cieq(k, "width")) {
        int pc = parse_percent(v);
        if (pc >= 0)
            n->width_percent = pc;
        else
            n->width = parse_length(v, n->width);
    } else if (cieq(k, "min-width")) {
        int pc = parse_percent(v);
        if (pc >= 0)
            n->min_width_percent = pc;
        else
            n->min_width = parse_length(v, n->min_width);
    } else if (cieq(k, "max-width")) {
        int pc = parse_percent(v);
        if (pc >= 0)
            n->max_width_percent = pc;
        else
            n->max_width = parse_length(v, n->max_width);
    } else if (cieq(k, "box-sizing"))
        n->box_sizing = cieq(v, "border-box");
    else if (cieq(k, "position"))
        n->position = cieq(v, "relative")   ? LITE_POSITION_RELATIVE
                      : cieq(v, "absolute") ? LITE_POSITION_ABSOLUTE
                      : cieq(v, "fixed")    ? LITE_POSITION_FIXED
                                            : LITE_POSITION_STATIC;
    else if (cieq(k, "transform")) {
        const char *p;
        if ((p = strstr(v, "translate(")) != NULL) {
            p += 10;
            n->translate_x = parse_length_token(p, 0);
            const char *comma = strchr(p, ',');
            if (comma)
                n->translate_y = parse_length_token(comma + 1, 0);
        }
        if ((p = strstr(v, "translateX(")) != NULL)
            n->translate_x = parse_length_token(p + 11, 0);
        if ((p = strstr(v, "translateY(")) != NULL)
            n->translate_y = parse_length_token(p + 11, 0);
        if ((p = strstr(v, "scale(")) != NULL) {
            double a = strtod(p + 6, NULL);
            if (a > 0.05 && a < 8)
                n->scale_x = (int)(a * 100);
            const char *comma = strchr(p, ',');
            double b = comma ? strtod(comma + 1, NULL) : a;
            if (b > 0.05 && b < 8)
                n->scale_y = (int)(b * 100);
        }
        if ((p = strstr(v, "matrix(")) != NULL) {
            double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
            if (sscanf(p + 7, "%lf,%lf,%lf,%lf,%lf,%lf", &a, &b, &c, &d, &tx, &ty) == 6) {
                n->scale_x = (int)(a * 100);
                n->scale_y = (int)(d * 100);
                n->translate_x = (int)tx;
                n->translate_y = (int)ty;
            }
        }
    } else if (cieq(k, "grid-auto-flow"))
        n->grid_auto_flow = strstr(v, "column") ? 1 : 0;
    else if (cieq(k, "grid-auto-columns")) {
        n->grid_auto_cols = parse_length(v, 0);
        if (n->grid_auto_cols < 0)
            n->grid_auto_cols = 0;
    } else if (cieq(k, "grid-auto-rows")) {
        n->grid_auto_rows = parse_length(v, 0);
        if (n->grid_auto_rows < 0)
            n->grid_auto_rows = 0;
    } else if (cieq(k, "top")) {
        n->offset_top = parse_length(v, 0);
        n->has_top = 1;
    } else if (cieq(k, "right")) {
        n->offset_right = parse_length(v, 0);
        n->has_right = 1;
    } else if (cieq(k, "bottom")) {
        n->offset_bottom = parse_length(v, 0);
        n->has_bottom = 1;
    } else if (cieq(k, "left")) {
        n->offset_left = parse_length(v, 0);
        n->has_left = 1;
    } else if (cieq(k, "inset")) {
        int a = 0, b = 0, c = 0, d = 0;
        char q[128];
        snprintf(q, sizeof(q), "%s", v);
        char *sv = NULL, *t[4] = {0};
        int z = 0;
        for (char *x = strtok_r(q, " \t", &sv); x && z < 4; x = strtok_r(NULL, " \t", &sv))
            t[z++] = x;
        if (z) {
            a = parse_length(t[0], 0);
            b = z > 1 ? parse_length(t[1], a) : a;
            c = z > 2 ? parse_length(t[2], a) : a;
            d = z > 3 ? parse_length(t[3], b) : b;
            n->offset_top = a;
            n->offset_right = b;
            n->offset_bottom = c;
            n->offset_left = d;
            n->has_top = n->has_right = n->has_bottom = n->has_left = 1;
        }
    } else if (cieq(k, "line-height")) {
        double d = strtod(v, NULL);
        n->line_height = strchr(v, 'p') ? parse_length(v, 0) : (int)(d * n->font_size);
    } else if (cieq(k, "letter-spacing"))
        n->letter_spacing = parse_length(v, 0);
    else if (cieq(k, "z-index"))
        n->z_index = atoi(v);
    else if (cieq(k, "visibility"))
        n->visibility = cieq(v, "hidden") || cieq(v, "collapse") ? 0 : 1;
    else if (cieq(k, "white-space"))
        n->white_space = cieq(v, "nowrap") || cieq(v, "pre") || cieq(v, "pre-wrap") ? 1 : 0;
    else if (cieq(k, "text-transform"))
        n->text_transform = cieq(v, "uppercase")    ? 1
                            : cieq(v, "lowercase")  ? 2
                            : cieq(v, "capitalize") ? 3
                                                    : 0;
    else if (cieq(k, "font-family")) {
        free(n->font_family);
        n->font_family = strdup(v);
    } else if (cieq(k, "font-style"))
        n->font_italic = cieq(v, "italic") || cieq(v, "oblique");
    else if (cieq(k, "font-variation-settings")) {
        free(n->font_variation);
        n->font_variation = strdup(v);
    }
}
static const char *custom_lookup(Node *n, const char *name) {
    static char value[1024];
    for (Node *cur = n; cur; cur = cur->parent) {
        const char *p = cur->custom_properties;
        int found = 0;
        while (p && *p) {
            while (*p == ';' || isspace((unsigned char)*p))
                p++;
            const char *colon = strchr(p, ':');
            if (!colon)
                break;
            const char *end = strchr(colon + 1, ';');
            if (!end)
                end = p + strlen(p);
            size_t nl = (size_t)(colon - p);
            if (strlen(name) == nl && !strncmp(p, name, nl)) {
                size_t l = (size_t)(end - colon - 1);
                if (l >= sizeof(value))
                    l = sizeof(value) - 1;
                memcpy(value, colon + 1, l);
                value[l] = 0;
                found = 1;
            }
            p = *end ? end + 1 : end;
        }
        if (found)
            return value;
    }
    return NULL;
}

static char *resolve_var_value(Node *n, const char *v) {
    char *work = strdup(v ? v : "");
    if (!work)
        return NULL;
    for (int pass = 0; pass < 16; pass++) {
        char *start = strstr(work, "var(");
        if (!start)
            break;
        char *q = start + 4;
        int depth = 1;
        char *close = q;
        while (*close && depth) {
            if (*close == '(')
                depth++;
            else if (*close == ')')
                depth--;
            if (depth)
                close++;
        }
        if (!*close)
            break;
        char *comma = NULL;
        int nested = 0;
        for (char *x = q; x < close; x++) {
            if (*x == '(')
                nested++;
            else if (*x == ')')
                nested--;
            else if (*x == ',' && nested == 0) {
                comma = x;
                break;
            }
        }
        char *name_end = comma ? comma : close;
        while (name_end > q && isspace((unsigned char)name_end[-1]))
            name_end--;
        while (q < name_end && isspace((unsigned char)*q))
            q++;
        char name[128];
        size_t nl = (size_t)(name_end - q);
        if (nl >= sizeof(name))
            nl = sizeof(name) - 1;
        memcpy(name, q, nl);
        name[nl] = 0;
        const char *replacement = custom_lookup(n, name);
        char *fallback = NULL;
        if (!replacement && comma) {
            fallback = dup_trim(comma + 1, (size_t)(close - comma - 1));
            replacement = fallback;
        }
        if (!replacement) {
            free(fallback);
            break;
        }
        size_t pre = (size_t)(start - work), suf = strlen(close + 1), rl = strlen(replacement);
        char *next = calloc(pre + rl + suf + 1, 1);
        if (!next) {
            free(fallback);
            break;
        }
        memcpy(next, work, pre);
        memcpy(next + pre, replacement, rl);
        memcpy(next + pre + rl, close + 1, suf);
        free(fallback);
        free(work);
        work = next;
    }
    return work;
}

static int next_declaration(const char **cursor, char **segment) {
    const char *start = *cursor;
    const char *p = start;
    int paren = 0, bracket = 0;
    char quote = 0;
    while (*p) {
        if (quote) {
            if (*p == '\\' && p[1]) p++;
            else if (*p == quote) quote = 0;
        } else if (*p == '\'' || *p == '"') quote = *p;
        else if (*p == '(') paren++;
        else if (*p == ')' && paren) paren--;
        else if (*p == '[') bracket++;
        else if (*p == ']' && bracket) bracket--;
        else if (*p == ';' && !paren && !bracket) break;
        p++;
    }
    if (p == start && !*p) return 0;
    *segment = dup_trim(start, (size_t)(p - start));
    *cursor = *p ? p + 1 : p;
    return *segment != NULL;
}

static void apply_declarations(Node *n, const char *src) {
    if (!n || !src) return;
    size_t source_len = strlen(src);
    char *clean = calloc(source_len + 1, 1);
    if (!clean) return;
    size_t out = 0;
    char quote = 0;
    for (size_t i = 0; i < source_len; i++) {
        if (quote) {
            clean[out++] = src[i];
            if (src[i] == '\\' && i + 1 < source_len) clean[out++] = src[++i];
            else if (src[i] == quote) quote = 0;
        } else if (src[i] == '\'' || src[i] == '"') {
            quote = src[i]; clean[out++] = src[i];
        } else if (src[i] == '/' && i + 1 < source_len && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < source_len && !(src[i] == '*' && src[i + 1] == '/')) i++;
            if (i + 1 < source_len) i++;
        } else clean[out++] = src[i];
    }
    const char *cursor = clean;
    char *segment = NULL;
    while (next_declaration(&cursor, &segment)) {
        char quote = 0;
        int paren = 0;
        char *colon = NULL;
        for (char *p = segment; *p; p++) {
            if (quote) {
                if (*p == '\\' && p[1]) p++;
                else if (*p == quote) quote = 0;
            } else if (*p == '\'' || *p == '"') quote = *p;
            else if (*p == '(') paren++;
            else if (*p == ')' && paren) paren--;
            else if (*p == ':' && !paren) { colon = p; break; }
        }
        if (colon) {
            *colon++ = 0;
            char *key = trim(segment);
            char *value = trim(colon);
            if (key[0] == '-' && key[1] == '-') {
                declaration(n, key, value);
            } else {
                char *important = NULL;
                for (char *p = value; *p; p++) {
                    if (*p == '!' && !strncasecmp(p, "!important", 10)) {
                        important = p;
                        break;
                    }
                }
                int is_important = important != NULL;
                if (is_important) *important = 0;
                if (is_important == important_pass) {
                    char *resolved = resolve_var_value(n, trim(value));
                    if (resolved) {
                        declaration(n, key, resolved);
                        free(resolved);
                    }
                }
            }
        }
        free(segment);
        segment = NULL;
    }
    free(clean);
}
static int class_has(const char *classes, const char *name) {
    if (!classes || !name)
        return 0;
    size_t n = strlen(name);
    const char *p = classes;
    while (*p) {
        while (isspace((unsigned char)*p))
            p++;
        const char *q = p;
        while (*q && !isspace((unsigned char)*q))
            q++;
        if ((size_t)(q - p) == n && !strncasecmp(p, name, n))
            return 1;
        p = q;
    }
    return 0;
}
static int element_index(const Node *n) {
    if (!n || !n->parent)
        return 0;
    int i = 0;
    for (const Node *c = n->parent->first; c; c = c->next)
        if (c->tag && c->tag[0] != '#') {
            i++;
            if (c == n)
                return i;
        }
    return 0;
}
static int simple_match(Node *n, const char *s, size_t len, int *spec) {
    if (!n || !n->tag || n->tag[0] == '#' || !s || !len)
        return 0;
    char *q = dup_trim(s, len);
    if (!q)
        return 0;
    int ok = 1;
    char *p = q;
    if (*p == '*')
        p++;
    else if (isalpha((unsigned char)*p)) {
        char *e = p;
        while (*e && (isalnum((unsigned char)*e) || *e == '-' || *e == '_'))
            e++;
        char z = *e;
        *e = 0;
        ok = cieq(n->tag, p);
        *e = z;
        p = e;
        *spec += 1;
    }
    while (ok && *p) {
        if (*p == '#' || *p == '.') {
            char kind = *p++;
            char *e = p;
            while (*e && (isalnum((unsigned char)*e) || *e == '-' || *e == '_'))
                e++;
            if (e == p) {
                ok = 0;
                break;
            }
            char z = *e;
            *e = 0;
            ok = kind == '#' ? (n->id && cieq(n->id, p)) : class_has(n->cls, p);
            *e = z;
            *spec += kind == '#' ? 100 : 10;
            p = e;
        } else if (*p == '[') {
            char *e = strchr(p, ']');
            if (!e) {
                ok = 0;
                break;
            }
            char z = *e;
            *e = 0;
            char *a = p + 1;
            while (isspace((unsigned char)*a))
                a++;
            char *eq = strchr(a, '=');
            if (eq)
                *eq++ = 0;
            char *name = trim(a);
            const char *v = dom_get_attribute(n, name);
            if (!eq)
                ok = v != NULL;
            else {
                while (isspace((unsigned char)*eq))
                    eq++;
                size_t vl = strlen(eq);
                while (vl && isspace((unsigned char)eq[vl - 1]))
                    eq[--vl] = 0;
                if (vl >= 2 &&
                    ((*eq == '\'' && eq[vl - 1] == '\'') || (*eq == '"' && eq[vl - 1] == '"'))) {
                    eq[vl - 1] = 0;
                    eq++;
                }
                ok = v && strcmp(v, eq) == 0;
            }
            *e = z;
            *spec += 10;
            p = e + 1;
        } else if (*p == ':') {
            p++;
            int pseudo_element = 0;
            if (*p == ':') {
                pseudo_element = 1;
                p++;
            }
            char *e = p;
            while (*e && (isalnum((unsigned char)*e) || *e == '-'))
                e++;
            char z = *e;
            *e = 0;
            char name[64];
            snprintf(name, sizeof(name), "%s", p);
            *e = z;
            p = e;
            char *arg = NULL;
            if (*p == '(') {
                char *close = strchr(p, ')');
                if (!close) {
                    ok = 0;
                    break;
                }
                *close = 0;
                arg = p + 1;
                p = close + 1;
            }
            int idx = element_index(n), total = 0;
            for (Node *c = n->parent ? n->parent->first : NULL; c; c = c->next)
                if (c->tag && c->tag[0] != '#')
                    total++;
            if (pseudo_element) {
                *spec += 1;
                ok = 0;
            } else {
                *spec += 10;
                if (!strcmp(name, "focus-visible")) {
                    const char *focused = dom_get_attribute(n, "data-lite-focus-visible");
                    ok = focused && (!strcmp(focused, "true") || !strcmp(focused, "1"));
                } else if (!strcmp(name, "focus")) {
                    const char *focused = dom_get_attribute(n, "data-lite-focused");
                    ok = focused && (!strcmp(focused, "true") || !strcmp(focused, "1"));
                } else if (!strcmp(name, "hover") || !strcmp(name, "active") || !strcmp(name, "visited") || !strcmp(name, "link")) {
                    const char *state = dom_get_attribute(n, !strcmp(name, "hover") ? "data-lite-hover" : !strcmp(name, "active") ? "data-lite-active" : !strcmp(name, "visited") ? "data-lite-visited" : "href");
                    ok = state && (!strcmp(name, "link") || !strcmp(state, "true") || !strcmp(state, "1"));
                } else if (!strcmp(name, "first-child"))
                    ok = idx == 1;
                else if (!strcmp(name, "last-child"))
                    ok = idx > 0 && idx == total;
                else if (!strcmp(name, "only-child"))
                    ok = idx == 1 && total == 1;
                else if (!strcmp(name, "root"))
                    ok = n->parent && cieq(n->parent->tag, "document");
                else if (!strcmp(name, "nth-child") && arg) {
                    char *a = trim(arg);
                    if (!strcasecmp(a, "odd")) ok = idx > 0 && idx % 2 == 1;
                    else if (!strcasecmp(a, "even")) ok = idx > 0 && idx % 2 == 0;
                    else {
                        char *an = strchr(a, 'n');
                        if (an) {
                            int coefficient = an == a || (an == a + 1 && *a == '+') ? 1 :
                                              an == a + 1 && *a == '-' ? -1 : atoi(a);
                            int offset = atoi(an + 1), delta = idx - offset;
                            ok = coefficient != 0 && delta % coefficient == 0 && delta / coefficient >= 0;
                        } else ok = idx == atoi(a);
                    }
                } else if (!strcmp(name, "empty")) {
                    ok = n->first == NULL && (!n->text || n->text[0] == 0);
                } else if (!strcmp(name, "checked")) {
                    ok = dom_get_attribute(n, "checked") != NULL;
                } else if (!strcmp(name, "disabled")) {
                    ok = dom_get_attribute(n, "disabled") != NULL;
                } else if (!strcmp(name, "enabled")) {
                    ok = dom_get_attribute(n, "disabled") == NULL;
                } else if (!strcmp(name, "required")) {
                    ok = dom_get_attribute(n, "required") != NULL;
                } else if (!strcmp(name, "optional")) {
                    ok = dom_get_attribute(n, "required") == NULL;
                } else if (!strcmp(name, "first-of-type") || !strcmp(name, "last-of-type") ||
                           !strcmp(name, "only-of-type") || !strcmp(name, "nth-of-type")) {
                    int type_index = 0, type_total = 0, type_last = 0;
                    for (Node *c = n->parent ? n->parent->first : NULL; c; c = c->next) {
                        if (c->tag && cieq(c->tag, n->tag)) {
                            type_total++;
                            if (c == n) type_index = type_total;
                            type_last = c == n;
                        }
                    }
                    if (!strcmp(name, "first-of-type"))
                        ok = type_index == 1;
                    else if (!strcmp(name, "last-of-type"))
                        ok = type_last;
                    else if (!strcmp(name, "only-of-type"))
                        ok = type_total == 1;
                    else if (arg) {
                        char *a = trim(arg);
                        if (!strcmp(a, "odd")) ok = type_index % 2 == 1;
                        else if (!strcmp(a, "even")) ok = type_index > 0 && type_index % 2 == 0;
                        else ok = type_index == atoi(a);
                    } else ok = 0;
                } else if (!strcmp(name, "not") && arg) {
                    int sub = 0;
                    ok = !simple_match(n, arg, strlen(arg), &sub);
                    *spec += sub - 10;
                } else
                    ok = 0;
            }
        } else {
            ok = 0;
        }
    }
    free(q);
    return ok;
}
static int match_selector_parts(Node *node, char **parts, char *comb, int index, int *specificity) {
    if (!node || index < 0)
        return 0;
    int local = 0;
    if (!simple_match(node, parts[index], strlen(parts[index]), &local))
        return 0;
    if (index == 0) {
        *specificity += local;
        return 1;
    }
    char relation = comb[index - 1];
    if (relation == '>') {
        int child_spec = 0;
        if (match_selector_parts(node->parent, parts, comb, index - 1, &child_spec)) {
            *specificity += local + child_spec;
            return 1;
        }
        return 0;
    }
    if (relation == '+') {
        Node *previous = NULL;
        for (Node *c = node->parent ? node->parent->first : NULL; c && c != node; c = c->next)
            if (c->tag && c->tag[0] != '#')
                previous = c;
        int sibling_spec = 0;
        if (match_selector_parts(previous, parts, comb, index - 1, &sibling_spec)) {
            *specificity += local + sibling_spec;
            return 1;
        }
        return 0;
    }
    for (Node *ancestor = node->parent; ancestor; ancestor = ancestor->parent) {
        int ancestor_spec = 0;
        if (match_selector_parts(ancestor, parts, comb, index - 1, &ancestor_spec)) {
            *specificity += local + ancestor_spec;
            return 1;
        }
    }
    return 0;
}
static int selector_match(Node *n, const char *selector, int *specificity) {
    if (!n || !selector)
        return 0;
    char *buf = strdup(selector);
    if (!buf)
        return 0;
    char *parts[32];
    char comb[32] = {0};
    int count = 0;
    char *start = buf;
    int bracket = 0, paren = 0;
    for (char *p = buf;; p++) {
        char c = *p;
        if (c == '[')
            bracket++;
        else if (c == ']' && bracket)
            bracket--;
        else if (c == '(')
            paren++;
        else if (c == ')' && paren)
            paren--;
        if (c == 0 || (!bracket && !paren && (isspace((unsigned char)c) || c == '>' || c == '+'))) {
            if (p > start && count < 31) {
                *p = 0;
                parts[count++] = start;
            }
            if (count > 0 && (c == '>' || c == '+'))
                comb[count - 1] = c;
            else if (count > 0 && isspace((unsigned char)c) && comb[count - 1] == 0)
                comb[count - 1] = ' ';
            if (c == 0)
                break;
            start = p + 1;
        }
    }
    int total = 0, ok = count > 0 && match_selector_parts(n, parts, comb, count - 1, &total);
    free(buf);
    if (ok && specificity)
        *specificity = total;
    return ok;
}
int css_matches_selector(Node *node, const char *selector) {
    int specificity = 0;
    return selector_match(node, selector, &specificity);
}
static void add_rule(const char *sel, const char *decl) {
    Rule *r = (Rule *)calloc(1, sizeof(Rule));
    if (!r)
        return;
    r->selector = strdup(sel);
    r->declarations = strdup(decl);
    if (!r->selector || !r->declarations) {
        free(r->selector);
        free(r->declarations);
        free(r);
        return;
    }
    r->order = rule_order++;
    int spec = 0;
    Node dummy = {0};
    dummy.tag = "__specificity_probe__";
    (void)selector_match(&dummy, sel, &spec);
    r->specificity = spec;
    if (!rules)
        rules = r;
    else {
        Rule *t = rules;
        while (t->next)
            t = t->next;
        t->next = r;
    }
}
static void add_pseudo_rule(const char *selector, const char *decl, int after) {
    PseudoRule *p = (PseudoRule *)calloc(1, sizeof(PseudoRule));
    if (!p)
        return;
    p->selector = strdup(selector);
    p->declarations = strdup(decl);
    if (!p->selector || !p->declarations) {
        free(p->selector);
        free(p->declarations);
        free(p);
        return;
    }
    p->after = after;
    if (!pseudo_rules)
        pseudo_rules = p;
    else {
        PseudoRule *t = pseudo_rules;
        while (t->next)
            t = t->next;
        t->next = p;
    }
}
static void free_pseudo_rules(void) {
    while (pseudo_rules) {
        PseudoRule *n = pseudo_rules->next;
        free(pseudo_rules->selector);
        free(pseudo_rules->declarations);
        free(pseudo_rules);
        pseudo_rules = n;
    }
}
static char *pseudo_content(const char *decl, Node *node) {
    const char *p = strstr(decl, "content");
    if (!p)
        return NULL;
    p = strchr(p, ':');
    if (!p)
        return NULL;
    p++;
    while (isspace((unsigned char)*p))
        p++;
    if (!strncmp(p, "attr(", 5)) {
        p += 5;
        const char *e = strchr(p, ')');
        if (!e)
            return NULL;
        char *name = dup_trim(p, (size_t)(e - p));
        if (!name)
            return NULL;
        const char *value = dom_get_attribute(node, trim(name));
        char *result = value ? strdup(value) : strdup("");
        free(name);
        return result;
    }
    if (*p != '\'' && *p != '"')
        return NULL;
    char q = *p++;
    const char *e = strchr(p, q);
    if (!e)
        return NULL;
    return dup_trim(p, (size_t)(e - p));
}
static void apply_pseudo_nodes(Node *n) {
    if (!n || (n->tag && !strcmp(n->tag, "#text")))
        return;
    for (PseudoRule *r = pseudo_rules; r; r = r->next) {
        int spec = 0;
        if (selector_match(n, r->selector, &spec)) {
            char *content = pseudo_content(r->declarations, n);
            if (content) {
                Node *t = (Node *)calloc(1, sizeof(Node));
                if (!t) {
                    free(content);
                    continue;
                }
                t->tag = strdup("#text");
                t->text = content;
                t->font_size = n->font_size;
                t->color = n->color;
                t->scale_x = t->scale_y = 100;
                apply_declarations(t, r->declarations);
                if (r->after) {
                    t->parent = n;
                    if (n->last)
                        n->last->next = t;
                    else
                        n->first = t;
                    n->last = t;
                } else {
                    t->parent = n;
                    t->next = n->first;
                    n->first = t;
                    if (!n->last)
                        n->last = t;
                }
            }
        }
    }
    for (Node *c = n->first; c; c = c->next)
        apply_pseudo_nodes(c);
}
static int media_group_matches(const char *group) {
    int minw = -1, maxw = -1;
    char *copy = strdup(group ? group : "");
    if (!copy)
        return 0;
    char *q = strstr(copy, "min-width");
    if (q) {
        q = strchr(q, ':');
        if (q)
            minw = parse_length(q + 1, -1);
    }
    q = strstr(copy, "max-width");
    if (q) {
        q = strchr(q, ':');
        if (q)
            maxw = parse_length(q + 1, -1);
    }
    q = strstr(copy, "width<=");
    if (q)
        maxw = parse_length(q + 7, maxw);
    q = strstr(copy, "width >=");
    if (q)
        minw = parse_length(q + 8, minw);
    q = strstr(copy, "width>=");
    if (q)
        minw = parse_length(q + 7, minw);
    int ok =
        (minw < 0 || active_viewport_width >= minw) && (maxw < 0 || active_viewport_width <= maxw);
    if (strstr(copy, "orientation")) {
        q = strchr(strstr(copy, "orientation"), ':');
        if (q) {
            q++;
            while (isspace((unsigned char)*q)) q++;
            if (!strncmp(q, "portrait", 8) && active_viewport_width > 600) ok = 0;
            if (!strncmp(q, "landscape", 9) && active_viewport_width <= 600) ok = 0;
        }
    }
    if (strstr(copy, "hover: hover") || strstr(copy, "hover:hover") ||
        strstr(copy, "pointer: fine") || strstr(copy, "pointer:fine"))
        ok = 0;
    q = strstr(copy, "prefers-color-scheme");
    if (q) {
        q = strchr(q, ':');
        if (q) {
            q++;
            while (isspace((unsigned char)*q))
                q++;
            if (!strncmp(q, "dark", 4) && !atomic_load(&system_dark_scheme))
                ok = 0;
            if (!strncmp(q, "light", 5) && atomic_load(&system_dark_scheme))
                ok = 0;
        }
    }
    q = strstr(copy, "prefers-reduced-motion");
    if (q) {
        q = strchr(q, ':');
        if (q) {
            q++;
            while (isspace((unsigned char)*q))
                q++;
            if (!strncmp(q, "reduce", 6))
                ok = 0;
        }
    }
    q = strstr(copy, "prefers-reduced-transparency");
    if (q) {
        q = strchr(q, ':');
        if (q) {
            q++;
            while (isspace((unsigned char)*q))
                q++;
            if (!strncmp(q, "reduce", 6))
                ok = 0;
        }
    }
    free(copy);
    return ok;
}
static int media_matches(const char *condition) {
    char *copy = strdup(condition ? condition : "");
    if (!copy)
        return 0;
    int matched = 0;
    char *save = NULL;
    for (char *g = strtok_r(copy, ",", &save); g; g = strtok_r(NULL, ",", &save))
        if (media_group_matches(g)) {
            matched = 1;
            break;
        }
    free(copy);
    return matched;
}

static const char *css_find_open_brace(const char *p) {
    char quote = 0;
    int paren = 0, bracket = 0;
    while (*p) {
        if (quote) {
            if (*p == '\\' && p[1]) p++;
            else if (*p == quote) quote = 0;
        } else if (*p == '\'' || *p == '"') quote = *p;
        else if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            if (!e) return NULL;
            p = e + 1;
        } else if (*p == '(') paren++;
        else if (*p == ')' && paren) paren--;
        else if (*p == '[') bracket++;
        else if (*p == ']' && bracket) bracket--;
        else if (*p == '{' && !paren && !bracket) return p;
        p++;
    }
    return NULL;
}

static const char *css_find_close_brace(const char *p) {
    int depth = 1;
    char quote = 0;
    while (*p && depth) {
        if (quote) {
            if (*p == '\\' && p[1]) p++;
            else if (*p == quote) quote = 0;
        } else if (*p == '\'' || *p == '"') quote = *p;
        else if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            if (!e) return NULL;
            p = e + 1;
        } else if (*p == '{') depth++;
        else if (*p == '}') depth--;
        if (depth) p++;
    }
    return depth == 0 ? p : NULL;
}

static int supports_condition(const char *condition) {
    char *copy = strdup(condition ? condition : "");
    if (!copy) return 0;
    char *c = trim(copy);
    int result = 0;
    if (!strncasecmp(c, "not ", 4)) result = !supports_condition(c + 4);
    else if (!strncasecmp(c, "selector(", 9)) {
        const char *end = strrchr(c, ')');
        result = end && end > c + 9 && (strstr(c, ":") || strchr(c, '.') || strchr(c, '#'));
    } else {
        char *open = strchr(c, '('), *colon = open ? strchr(open, ':') : NULL;
        if (open && colon) {
            *colon = 0;
            char *property = trim(open + 1);
            result = cieq(property, "display") || cieq(property, "color") ||
                     cieq(property, "background") || cieq(property, "background-color") ||
                     cieq(property, "width") || cieq(property, "height") ||
                     cieq(property, "position") || cieq(property, "flex") ||
                     cieq(property, "grid") || cieq(property, "font-family") ||
                     cieq(property, "transform") || cieq(property, "gap");
        }
    }
    free(copy);
    return result;
}

static void add_selector_list(const char *selectors, const char *decl) {
    const char *start = selectors;
    char quote = 0;
    int paren = 0, bracket = 0;
    for (const char *p = selectors;; p++) {
        char c = *p;
        if (quote) {
            if (c == '\\' && p[1]) p++;
            else if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') quote = c;
        else if (c == '(') paren++;
        else if (c == ')' && paren) paren--;
        else if (c == '[') bracket++;
        else if (c == ']' && bracket) bracket--;
        if ((!c || (c == ',' && !paren && !bracket)) && !quote) {
            char *selector = dup_trim(start, (size_t)(p - start));
            if (selector && *selector) {
                char *before = strstr(selector, "::before"), *after = strstr(selector, "::after");
                if (!before && !after) {
                    before = strstr(selector, ":before");
                    after = strstr(selector, ":after");
                }
                if (before || after) {
                    char *mark = before ? before : after;
                    *mark = 0;
                    add_pseudo_rule(trim(selector), decl, after != NULL);
                } else add_rule(selector, decl);
            }
            free(selector);
            if (!c) break;
            start = p + 1;
        }
    }
}

static void parse_stylesheet(const char *css) {
    if (!css) return;
    const char *p = css;
    while (*p) {
        while (isspace((unsigned char)*p)) p++;
        if (!*p) break;
        if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            if (!e) break;
            p = e + 2;
            continue;
        }
        const char *open = css_find_open_brace(p);
        if (!open) break;
        const char *close = css_find_close_brace(open + 1);
        if (!close) break;
        char *prelude = dup_trim(p, (size_t)(open - p));
        if (!prelude) break;
        char *body = dup_trim(open + 1, (size_t)(close - open - 1));
        if (!body) { free(prelude); break; }
        if (!strncasecmp(prelude, "@media", 6)) {
            if (media_matches(prelude + 6)) parse_stylesheet(body);
        } else if (!strncasecmp(prelude, "@supports", 9)) {
            if (supports_condition(prelude + 9)) parse_stylesheet(body);
        } else if (!strncasecmp(prelude, "@font-face", 10) ||
                   !strncasecmp(prelude, "@keyframes", 10) ||
                   !strncasecmp(prelude, "@-webkit-keyframes", 18) ||
                   !strncasecmp(prelude, "@container", 10) ||
                   !strncasecmp(prelude, "@layer", 6)) {
            if (!strncasecmp(prelude, "@layer", 6)) parse_stylesheet(body);
        } else if (prelude[0] != '@') add_selector_list(prelude, body);
        free(prelude);
        free(body);
        p = close + 1;
    }
}
static void collect_styles(Node *n) {
    if (!n)
        return;
    for (Node *c = n->first; c; c = c->next) {
        if (cieq(c->tag, "style")) {
            size_t len = 0;
            for (Node *t = c->first; t; t = t->next)
                if (t->text)
                    len += strlen(t->text);
            char *b = (char *)calloc(len + 1, 1);
            if (b) {
                size_t at = 0;
                for (Node *t = c->first; t; t = t->next)
                    if (t->text) {
                        size_t z = strlen(t->text);
                        memcpy(b + at, t->text, z);
                        at += z;
                    }
                parse_stylesheet(b);
                free(b);
            }
        }
        collect_styles(c);
    }
}
typedef struct {
    Rule *rule;
    int specificity;
} MatchedRule;
static int matched_compare(const void *a, const void *b) {
    const MatchedRule *x = a, *y = b;
    if (x->specificity != y->specificity)
        return x->specificity < y->specificity ? -1 : 1;
    return x->rule->order < y->rule->order ? -1 : x->rule->order > y->rule->order ? 1 : 0;
}
static void apply_rules(Node *n) {
    if (!n)
        return;
    for (Node *c = n->first; c; c = c->next) {
        c->color = n->color;
        c->font_size = n->font_size;
        c->font_weight = n->font_weight;
        c->line_height = n->line_height;
        c->letter_spacing = n->letter_spacing;
        c->text_align = n->text_align;
        c->text_transform = n->text_transform;
        c->font_italic = n->font_italic;
        c->white_space = n->white_space;
        if (n->font_family) {
            free(c->font_family);
            c->font_family = strdup(n->font_family);
        }
        if (n->font_variation) {
            free(c->font_variation);
            c->font_variation = strdup(n->font_variation);
        }
        size_t capacity = 16, count = 0;
        MatchedRule *matched = calloc(capacity, sizeof(*matched));
        for (Rule *r = rules; matched && r; r = r->next) {
            int spec = 0;
            if (selector_match(c, r->selector, &spec)) {
                if (count == capacity) {
                    capacity *= 2;
                    MatchedRule *next = realloc(matched, capacity * sizeof(*matched));
                    if (!next)
                        break;
                    matched = next;
                }
                matched[count++] = (MatchedRule){r, spec};
            }
        }
        if (matched && count > 1)
            qsort(matched, count, sizeof(*matched), matched_compare);
        for (int important = 0; important <= 1; important++) {
            important_pass = important;
            for (size_t i = 0; i < count; i++)
                apply_declarations(c, matched[i].rule->declarations);
            if (c->style)
                apply_declarations(c, c->style);
        }
        free(matched);
        important_pass = 0;
        if (cieq(c->tag, "head") || cieq(c->tag, "script") || cieq(c->tag, "style") ||
            cieq(c->tag, "meta") || cieq(c->tag, "title") || cieq(c->tag, "link")) {
            c->display_none = 1;
            c->display = LITE_DISPLAY_NONE;
        }
        if (cieq(c->tag, "html") || cieq(c->tag, "body") || cieq(c->tag, "div") ||
            cieq(c->tag, "p") || cieq(c->tag, "h1") || cieq(c->tag, "h2") || cieq(c->tag, "h3") ||
            cieq(c->tag, "h4") || cieq(c->tag, "h5") || cieq(c->tag, "h6") ||
            cieq(c->tag, "section") || cieq(c->tag, "article") || cieq(c->tag, "header") ||
            cieq(c->tag, "footer") || cieq(c->tag, "main") || cieq(c->tag, "ul") ||
            cieq(c->tag, "ol") || cieq(c->tag, "li") || cieq(c->tag, "blockquote") ||
            cieq(c->tag, "pre") || cieq(c->tag, "form"))
            if (c->display == LITE_DISPLAY_INLINE)
                c->display = LITE_DISPLAY_BLOCK;
        if (cieq(c->tag, "h1")) {
            if (c->font_size == 16)
                c->font_size = 32;
            c->font_weight = 700;
        } else if (cieq(c->tag, "h2")) {
            if (c->font_size == 16)
                c->font_size = 24;
            c->font_weight = 700;
        } else if (cieq(c->tag, "h3")) {
            if (c->font_size == 16)
                c->font_size = 19;
            c->font_weight = 700;
        } else if (cieq(c->tag, "b") || cieq(c->tag, "strong"))
            c->font_weight = 700;
        if (c->font_size < 8)
            c->font_size = 8;
        if (c->font_size > 72)
            c->font_size = 72;
        apply_rules(c);
    }
}
static void reset_computed_style(Node *n) {
    if (!n) return;
    n->display_none = 0; n->display = LITE_DISPLAY_INLINE;
    n->float_mode = LITE_FLOAT_NONE; n->position = LITE_POSITION_STATIC;
    n->flex_direction = n->flex_wrap = n->justify_content = n->align_items = 0;
    n->align_self = n->align_content = n->flex_grow = n->order = 0;
    n->flex_shrink = 1; n->flex_basis = -1;
    n->gap = n->row_gap = n->column_gap = 0;
    n->grid_cols = n->grid_rows = n->grid_column_start = n->grid_column_span = 0;
    n->grid_row_start = n->grid_row_span = n->justify_items = 0;
    n->grid_auto_flow = n->grid_auto_cols = n->grid_auto_rows = 0;
    memset(n->grid_tracks, 0, sizeof(n->grid_tracks)); memset(n->grid_fr, 0, sizeof(n->grid_fr));
    memset(n->grid_row_tracks, 0, sizeof(n->grid_row_tracks)); memset(n->grid_row_fr, 0, sizeof(n->grid_row_fr));
    n->width_percent = n->min_width_percent = n->max_width_percent = n->box_sizing = 0;
    n->width = n->height = n->min_width = n->max_width = 0;
    n->min_height = n->max_height = n->overflow = 0;
    n->color = 0xff202124u; n->background = n->border_color = 0;
    n->gradient_start = n->gradient_end = 0; n->has_gradient = n->gradient_angle = 0;
    n->translate_x = n->translate_y = 0; n->scale_x = n->scale_y = 100;
    n->font_size = 16; n->font_weight = 400; n->text_align = 0;
    n->margin = n->margin_top = n->margin_right = n->margin_bottom = n->margin_left = 0;
    n->padding = n->padding_top = n->padding_right = n->padding_bottom = n->padding_left = 0;
    n->border_width = n->border_radius = n->outline_width = n->outline_offset = 0;
    n->opacity = 100; n->outline_color = 0xff000000u;
    n->shadow_x = n->shadow_y = n->shadow_blur = 0; n->shadow_color = 0x66000000u;
    n->offset_top = n->offset_right = n->offset_bottom = n->offset_left = 0;
    n->has_top = n->has_right = n->has_bottom = n->has_left = 0;
    n->line_height = n->letter_spacing = n->z_index = n->text_transform = n->font_italic = n->white_space = 0;
    n->visibility = 1;
    free(n->font_family); n->font_family = NULL;
    free(n->font_variation); n->font_variation = NULL;
    free(n->custom_properties); n->custom_properties = NULL;
    for (Node *c = n->first; c; c = c->next) reset_computed_style(c);
}

void css_apply(Node *root, int viewport_width) {
    if (!root)
        return;
    pthread_mutex_lock(&css_mutex);
    while (rules) {
        Rule *n = rules->next;
        free(rules->selector);
        free(rules->declarations);
        free(rules);
        rules = n;
    }
    rule_order = 0;
    free_pseudo_rules();
    reset_computed_style(root);
    active_viewport_width = viewport_width > 0 ? viewport_width : 360;
    collect_styles(root);
    apply_rules(root);
    apply_pseudo_nodes(root);
    free_pseudo_rules();
    while (rules) {
        Rule *n = rules->next;
        free(rules->selector);
        free(rules->declarations);
        free(rules);
        rules = n;
    }
    pthread_mutex_unlock(&css_mutex);
}
