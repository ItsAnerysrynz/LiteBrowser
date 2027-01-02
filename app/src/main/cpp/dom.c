#include "lite_engine.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char *dup_range(const char *s, size_t n) {
    char *p = (char *)calloc(n + 1, 1);
    if (p)
        memcpy(p, s, n);
    return p;
}
static int ci_eq(const char *a, const char *b) {
    if (!a || !b)
        return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++))
            return 0;
    }
    return *a == *b;
}
static Node *node_new(const char *tag) {
    Node *n = (Node *)calloc(1, sizeof(Node));
    if (!n)
        return NULL;
    n->tag = strdup(tag ? tag : "");
    if (!n->tag) {
        free(n);
        return NULL;
    }
    n->color = 0xff202124;
    n->background = 0x00000000;
    n->font_size = 16;
    n->opacity = 100;
    n->shadow_color = 0x66000000u;
    n->flex_basis = -1;
    n->flex_shrink = 1;
    n->scale_x = 100;
    n->scale_y = 100;
    n->line_height = 0;
    n->visibility = 1;
    return n;
}
static void add_child(Node *p, Node *c) {
    c->parent = p;
    if (p->last)
        p->last->next = c;
    else
        p->first = c;
    p->last = c;
}
static char *attr_value(const char *s, const char *key) {
    size_t k = strlen(key);
    while (*s) {
        while (isspace((unsigned char)*s) || *s == '/')
            s++;
        if (!*s || *s == '>')
            break;
        const char *a = s;
        while (*s && !isspace((unsigned char)*s) && *s != '=' && *s != '>')
            s++;
        size_t al = s - a;
        while (isspace((unsigned char)*s))
            s++;
        if (*s == '=') {
            s++;
            while (isspace((unsigned char)*s))
                s++;
            char q = 0;
            if (*s == '"' || *s == '\'')
                q = *s++;
            const char *v = s;
            if (q) {
                while (*s && *s != q)
                    s++;
            } else {
                while (*s && !isspace((unsigned char)*s) && *s != '>')
                    s++;
            }
            if (al == k && strncasecmp(a, key, k) == 0)
                return dup_range(v, (size_t)(s - v));
            if (q && *s)
                s++;
        } else if (al == k && strncasecmp(a, key, k) == 0)
            return strdup("");
    }
    return NULL;
}

static void parse_attributes(Node *n, const char *s) {
    while (*s && *s != '>') {
        while (isspace((unsigned char)*s) || *s == '/')
            s++;
        if (!*s || *s == '>')
            break;
        const char *a = s;
        while (*s && !isspace((unsigned char)*s) && *s != '=' && *s != '>' && *s != '/')
            s++;
        size_t len = (size_t)(s - a);
        if (!len) {
            s++;
            continue;
        }
        char *name = dup_range(a, len);
        while (isspace((unsigned char)*s))
            s++;
        char *value = NULL;
        if (*s == '=') {
            s++;
            while (isspace((unsigned char)*s))
                s++;
            char quote = 0;
            if (*s == '"' || *s == '\'')
                quote = *s++;
            const char *v = s;
            if (quote) {
                while (*s && *s != quote)
                    s++;
            } else {
                while (*s && !isspace((unsigned char)*s) && *s != '>')
                    s++;
            }
            value = dup_range(v, (size_t)(s - v));
            if (quote && *s)
                s++;
        } else {
            value = strdup("");
        }
        if (name && value) {
            LiteAttr *at = (LiteAttr *)calloc(1, sizeof(LiteAttr));
            if (at) {
                at->name = name;
                at->value = value;
                LiteAttr **tail = &n->attributes;
                while (*tail)
                    tail = &(*tail)->next;
                *tail = at;
            } else {
                free(name);
                free(value);
            }
        } else {
            free(name);
            free(value);
        }
    }
}

static int is_void(const char *t) {
    return ci_eq(t, "area") || ci_eq(t, "base") || ci_eq(t, "br") || ci_eq(t, "col") ||
           ci_eq(t, "embed") || ci_eq(t, "hr") || ci_eq(t, "img") || ci_eq(t, "input") ||
           ci_eq(t, "link") || ci_eq(t, "meta") || ci_eq(t, "param") || ci_eq(t, "source") ||
           ci_eq(t, "track") || ci_eq(t, "wbr");
}
static void append_utf8(char *out, size_t *at, unsigned cp) {
    if (cp <= 0x7f)
        out[(*at)++] = (char)cp;
    else if (cp <= 0x7ff) {
        out[(*at)++] = (char)(0xc0 | (cp >> 6));
        out[(*at)++] = (char)(0x80 | (cp & 63));
    } else if (cp <= 0xffff) {
        out[(*at)++] = (char)(0xe0 | (cp >> 12));
        out[(*at)++] = (char)(0x80 | ((cp >> 6) & 63));
        out[(*at)++] = (char)(0x80 | (cp & 63));
    } else if (cp <= 0x10ffff) {
        out[(*at)++] = (char)(0xf0 | (cp >> 18));
        out[(*at)++] = (char)(0x80 | ((cp >> 12) & 63));
        out[(*at)++] = (char)(0x80 | ((cp >> 6) & 63));
        out[(*at)++] = (char)(0x80 | (cp & 63));
    }
}
static char *decode_entities(const char *src, size_t len) {
    char *out = (char *)calloc(len * 4 + 1, 1);
    if (!out)
        return NULL;
    size_t at = 0;
    for (size_t i = 0; i < len;) {
        if (src[i] == '&') {
            size_t j = i + 1;
            while (j < len && j - i <= 12 && src[j] != ';' && !isspace((unsigned char)src[j]) &&
                   src[j] != '&')
                j++;
            unsigned cp = 0;
            int known = 1;
            if (j < len && src[j] == ';') {
                size_t n = j - i - 1;
                const char *e = src + i + 1;
                if (n == 3 && !strncasecmp(e, "amp", 3))
                    cp = '&';
                else if (n == 2 && !strncasecmp(e, "lt", 2))
                    cp = '<';
                else if (n == 2 && !strncasecmp(e, "gt", 2))
                    cp = '>';
                else if (n == 4 && !strncasecmp(e, "quot", 4))
                    cp = '"';
                else if (n == 4 && !strncasecmp(e, "apos", 4))
                    cp = '\'';
                else if (n == 4 && !strncasecmp(e, "nbsp", 4))
                    cp = 0xa0;
                else if (n > 1 && e[0] == '#') {
                    char *end = NULL;
                    unsigned long v = (e[1] == 'x' || e[1] == 'X') ? strtoul(e + 2, &end, 16)
                                                                   : strtoul(e + 1, &end, 10);
                    if (end == src + j && v > 0 && v <= 0x10ffff)
                        cp = (unsigned)v;
                    else
                        known = 0;
                } else
                    known = 0;
                if (known) {
                    append_utf8(out, &at, cp);
                    i = j + 1;
                    continue;
                }
            }
        }
        out[at++] = src[i++];
    }
    out[at] = 0;
    return out;
}
static const char *find_rawtext_close(const char *p, const char *tag) {
    size_t n = strlen(tag);
    for (const char *q = p; *q; q++) {
        if (*q == '<' && q[1] == '/' && !strncasecmp(q + 2, tag, n) &&
            (isspace((unsigned char)q[2 + n]) || q[2 + n] == '>' || q[2 + n] == '/'))
            return q;
    }
    return NULL;
}
Node *dom_parse(const char *html) {
    if (!html || strlen(html) > 8u * 1024u * 1024u)
        return NULL;
    Node *root = node_new("document"), *cur = root;
    const char *p = html;
    size_t node_count = 1;
    if (!root)
        return NULL;
    while (p && *p) {
        if (*p == '<') {
            if (!strncmp(p, "<!--", 4)) {
                const char *e = strstr(p + 4, "-->");
                p = e ? e + 3 : p + strlen(p);
                continue;
            }
            const char *e = strchr(p, '>');
            if (!e)
                break;
            if (p[1] == '!' || p[1] == '?') {
                p = e + 1;
                continue;
            }
            if (p[1] == '/') {
                const char *a = p + 2;
                while (a < e && isspace((unsigned char)*a))
                    a++;
                const char *b = a;
                while (b < e && !isspace((unsigned char)*b) && *b != '>')
                    b++;
                char *closing = dup_range(a, (size_t)(b - a));
                Node *scan = cur;
                while (scan && scan->parent && !ci_eq(scan->tag, closing))
                    scan = scan->parent;
                if (scan && scan->parent)
                    cur = scan->parent;
                free(closing);
                p = e + 1;
                continue;
            }
            const char *q = p + 1;
            while (q < e && isspace((unsigned char)*q))
                q++;
            const char *ts = q;
            while (q < e && !isspace((unsigned char)*q) && *q != '/' && *q != '>')
                q++;
            if (q == ts) {
                p = e + 1;
                continue;
            }
            char *tag = dup_range(ts, (size_t)(q - ts));
            if (!tag) {
                p = e + 1;
                continue;
            }
            if (node_count >= 100000u) {
                free(tag);
                break;
            }
            Node *n = node_new(tag);
            free(tag);
            if (!n) {
                p = e + 1;
                continue;
            }
            n->id = attr_value(q, "id");
            n->cls = attr_value(q, "class");
            n->style = attr_value(q, "style");
            n->src = attr_value(q, "src");
            n->alt = attr_value(q, "alt");
            parse_attributes(n, q);
            add_child(cur, n);
            node_count++;
            const char *tail = e;
            while (tail > p && isspace((unsigned char)tail[-1]))
                tail--;
            if (!is_void(n->tag) && !(tail > p && tail[-1] == '/')) {
                size_t depth = 0;
                for (Node *d = cur; d; d = d->parent)
                    depth++;
                if (depth < 256)
                    cur = n;
            }
            p = e + 1;
            if (ci_eq(n->tag, "style") || ci_eq(n->tag, "script")) {
                const char *close = find_rawtext_close(p, n->tag);
                const char *end = close ? close : p + strlen(p);
                if (end > p) {
                    if (node_count < 100000u) {
                        Node *raw = node_new("#text");
                        if (raw) {
                            raw->text = dup_range(p, (size_t)(end - p));
                            add_child(n, raw);
                            node_count++;
                        }
                    }
                }
                p = end;
            }
        } else {
            const char *e = strchr(p, '<');
            if (!e)
                e = p + strlen(p);
            int nonspace = 0;
            for (const char *t = p; t < e; t++)
                if (!isspace((unsigned char)*t)) {
                    nonspace = 1;
                    break;
                }
            if (nonspace) {
                if (node_count < 100000u) {
                    Node *n = node_new("#text");
                    if (n) {
                        n->text = decode_entities(p, (size_t)(e - p));
                        if (n->text) {
                            add_child(cur, n);
                            node_count++;
                        } else {
                            dom_free(n);
                        }
                    }
                }
            }
            p = e;
        }
    }
    return root;
}

void dom_free(Node *n) {
    if (!n)
        return;
    Node *c = n->first;
    while (c) {
        Node *x = c->next;
        dom_free(c);
        c = x;
    }
    LiteAttr *a = n->attributes;
    while (a) {
        LiteAttr *next = a->next;
        free(a->name);
        free(a->value);
        free(a);
        a = next;
    }
    dom_remove_all_event_listeners(n);
    free(n->tag);
    free(n->text);
    free(n->id);
    free(n->cls);
    free(n->style);
    free(n->src);
    free(n->alt);
    free(n->custom_properties);
    free(n->font_family);
    free(n->font_variation);
    free(n);
}

Node *dom_create_element(const char *tag) { return node_new(tag ? tag : ""); }
Node *dom_create_text_node(const char *text) {
    Node *n = node_new("#text");
    if (n)
        n->text = strdup(text ? text : "");
    return n;
}
int dom_append_child(Node *parent, Node *child) {
    if (!parent || !child || parent == child || child->parent)
        return 0;
    size_t depth = 0;
    for (Node *p = parent; p; p = p->parent) {
        if (p == child)
            return 0;
        if (++depth >= 256)
            return 0;
    }
    add_child(parent, child);
    return 1;
}
int dom_remove_child(Node *parent, Node *child) {
    if (!parent || !child || child->parent != parent)
        return 0;
    Node **link = &parent->first;
    while (*link && *link != child)
        link = &(*link)->next;
    if (!*link)
        return 0;
    *link = child->next;
    if (parent->last == child) {
        parent->last = NULL;
        for (Node *n = parent->first; n; n = n->next)
            parent->last = n;
    }
    child->parent = NULL;
    child->next = NULL;
    return 1;
}
const char *dom_get_attribute(const Node *node, const char *name) {
    if (!node || !name)
        return NULL;
    for (LiteAttr *a = node->attributes; a; a = a->next)
        if (ci_eq(a->name, name))
            return a->value;
    if (ci_eq(name, "id"))
        return node->id;
    if (ci_eq(name, "class"))
        return node->cls;
    if (ci_eq(name, "style"))
        return node->style;
    if (ci_eq(name, "src"))
        return node->src;
    if (ci_eq(name, "alt"))
        return node->alt;
    return NULL;
}
int dom_set_attribute(Node *node, const char *name, const char *value) {
    if (!node || !name || !*name)
        return 0;
    for (LiteAttr *a = node->attributes; a; a = a->next) {
        if (ci_eq(a->name, name)) {
            char *v = strdup(value ? value : "");
            if (!v)
                return 0;
            free(a->value);
            a->value = v;
            goto sync;
        }
    }
    LiteAttr *a = (LiteAttr *)calloc(1, sizeof(LiteAttr));
    if (!a)
        return 0;
    a->name = strdup(name);
    a->value = strdup(value ? value : "");
    if (!a->name || !a->value) {
        free(a->name);
        free(a->value);
        free(a);
        return 0;
    }
    LiteAttr **tail = &node->attributes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = a;
sync:
    if (ci_eq(name, "id")) {
        free(node->id);
        node->id = strdup(value ? value : "");
    } else if (ci_eq(name, "class")) {
        free(node->cls);
        node->cls = strdup(value ? value : "");
    } else if (ci_eq(name, "style")) {
        free(node->style);
        node->style = strdup(value ? value : "");
    } else if (ci_eq(name, "src")) {
        free(node->src);
        node->src = strdup(value ? value : "");
    } else if (ci_eq(name, "alt")) {
        free(node->alt);
        node->alt = strdup(value ? value : "");
    }
    return 1;
}
int dom_remove_attribute(Node *node, const char *name) {
    if (!node || !name)
        return 0;
    LiteAttr **link = &node->attributes;
    while (*link && !ci_eq((*link)->name, name))
        link = &(*link)->next;
    if (!*link)
        return 0;
    LiteAttr *a = *link;
    *link = a->next;
    free(a->name);
    free(a->value);
    free(a);
    if (ci_eq(name, "id")) {
        free(node->id);
        node->id = NULL;
    } else if (ci_eq(name, "class")) {
        free(node->cls);
        node->cls = NULL;
    } else if (ci_eq(name, "style")) {
        free(node->style);
        node->style = NULL;
    } else if (ci_eq(name, "src")) {
        free(node->src);
        node->src = NULL;
    } else if (ci_eq(name, "alt")) {
        free(node->alt);
        node->alt = NULL;
    }
    return 1;
}
extern int css_matches_selector(Node *node, const char *selector);
static int matches_selector(const Node *n, const char *selector) {
    return css_matches_selector((Node *)n, selector);
}
static Node *query_walk(Node *n, const char *sel, Node **out, size_t cap, size_t *count) {
    for (; n; n = n->next) {
        if (matches_selector(n, sel)) {
            if (out && *count < cap)
                out[*count] = n;
            (*count)++;
        }
        if (n->first)
            query_walk(n->first, sel, out, cap, count);
    }
    return NULL;
}
Node *dom_query_selector(Node *root, const char *selector) {
    if (!root || !selector)
        return NULL;
    Node *stack[1];
    size_t count = 0;
    query_walk(root->first, selector, stack, 1, &count);
    return count ? stack[0] : NULL;
}
size_t dom_query_selector_all(Node *root, const char *selector, Node **out, size_t capacity) {
    if (!root || !selector)
        return 0;
    size_t count = 0;
    query_walk(root->first, selector, out, capacity, &count);
    return count < capacity ? count : capacity;
}
Node *dom_get_element_by_id(Node *root, const char *id) {
    if (!root || !id)
        return NULL;
    for (Node *n = root->first; n;) {
        if (n->id && !strcmp(n->id, id))
            return n;
        if (n->first) {
            n = n->first;
            continue;
        }
        while (n && n != root && !n->next)
            n = n->parent;
        if (!n || n == root)
            break;
        n = n->next;
    }
    return NULL;
}
static void text_append(const Node *n, char **buf, size_t *len, size_t *cap) {
    if (!n)
        return;
    if (n->text) {
        size_t add = strlen(n->text);
        if (add > SIZE_MAX - *len - 1)
            return;
        size_t need = *len + add + 1;
        if (need > *cap) {
            if (need > SIZE_MAX / 2)
                return;
            size_t nc = need * 2;
            char *b = realloc(*buf, nc);
            if (!b)
                return;
            *buf = b;
            *cap = nc;
        }
        memcpy(*buf + *len, n->text, add);
        *len += add;
        (*buf)[*len] = 0;
    }
    for (const Node *c = n->first; c; c = c->next)
        text_append(c, buf, len, cap);
}
char *dom_text_content(const Node *node) {
    char *buf = (char *)calloc(1, 1);
    size_t len = 0, cap = 1;
    if (!buf)
        return NULL;
    text_append(node, &buf, &len, &cap);
    return buf;
}
static int serialize_reserve(char **buf, size_t *len, size_t *cap, size_t add) {
    if (add > SIZE_MAX - *len - 1) return 0;
    size_t need = *len + add + 1;
    if (need <= *cap) return 1;
    size_t next = *cap ? *cap : 128;
    while (next < need) { if (next > SIZE_MAX / 2) return 0; next *= 2; }
    char *p = realloc(*buf, next);
    if (!p) return 0;
    *buf = p; *cap = next; return 1;
}
static int serialize_add(char **buf, size_t *len, size_t *cap, const char *s) {
    size_t n = strlen(s);
    if (!serialize_reserve(buf, len, cap, n)) return 0;
    memcpy(*buf + *len, s, n); *len += n; (*buf)[*len] = 0; return 1;
}
static int serialize_escaped(char **buf, size_t *len, size_t *cap, const char *s, int attr) {
    for (; s && *s; s++) {
        const char *r = NULL;
        if (*s == '&') r = "&amp;"; else if (*s == '<') r = "&lt;";
        else if (*s == '>') r = "&gt;"; else if (attr && *s == '"') r = "&quot;";
        if (r) { if (!serialize_add(buf, len, cap, r)) return 0; }
        else { if (!serialize_reserve(buf, len, cap, 1)) return 0; (*buf)[(*len)++] = *s; (*buf)[*len] = 0; }
    }
    return 1;
}
static int serialize_node(const Node *n, char **buf, size_t *len, size_t *cap) {
    if (!n) return 1;
    if (!strcmp(n->tag, "#text")) return serialize_escaped(buf, len, cap, n->text ? n->text : "", 0);
    if (!serialize_add(buf, len, cap, "<") || !serialize_add(buf, len, cap, n->tag)) return 0;
    for (const LiteAttr *a = n->attributes; a; a = a->next) {
        if (!serialize_add(buf, len, cap, " ") || !serialize_add(buf, len, cap, a->name) ||
            !serialize_add(buf, len, cap, "=\"") || !serialize_escaped(buf, len, cap, a->value, 1) ||
            !serialize_add(buf, len, cap, "\"")) return 0;
    }
    if (is_void(n->tag)) return serialize_add(buf, len, cap, ">");
    if (!serialize_add(buf, len, cap, ">")) return 0;
    for (const Node *c = n->first; c; c = c->next) if (!serialize_node(c, buf, len, cap)) return 0;
    return serialize_add(buf, len, cap, "</") && serialize_add(buf, len, cap, n->tag) && serialize_add(buf, len, cap, ">");
}
char *dom_serialize(const Node *node) {
    char *buf = calloc(1, 1); size_t len = 0, cap = 1;
    if (!buf) return NULL;
    if (node && !strcmp(node->tag, "document")) {
        for (const Node *c = node->first; c; c = c->next) if (!serialize_node(c, &buf, &len, &cap)) { free(buf); return NULL; }
    } else if (!serialize_node(node, &buf, &len, &cap)) { free(buf); return NULL; }
    return buf;
}

int dom_set_text_content(Node *node, const char *text) {
    if (!node)
        return 0;
    Node *c = node->first;
    while (c) {
        Node *next = c->next;
        dom_free(c);
        c = next;
    }
    node->first = node->last = NULL;
    if (text && *text) {
        Node *t = dom_create_text_node(text);
        if (!t)
            return 0;
        add_child(node, t);
    }
    return 1;
}

static void cleanup_listeners(Node *node) {
    LiteEventListener **link = &node->listeners;
    while (*link) {
        LiteEventListener *l = *link;
        if (l->removed) {
            *link = l->next;
            free(l->type);
            free(l);
        } else
            link = &l->next;
    }
}
void dom_remove_all_event_listeners(Node *node) {
    if (!node)
        return;
    if (node->dispatch_depth) {
        for (LiteEventListener *l = node->listeners; l; l = l->next)
            l->removed = 1;
        return;
    }
    LiteEventListener *l = node->listeners;
    while (l) {
        LiteEventListener *next = l->next;
        free(l->type);
        free(l);
        l = next;
    }
    node->listeners = NULL;
}
int dom_add_event_listener(Node *node, const char *type, LiteEventCallback cb, void *userdata,
                           int capture, int once) {
    if (!node || !type || !*type || !cb)
        return 0;
    for (LiteEventListener *l = node->listeners; l; l = l->next)
        if (!l->removed && l->callback == cb && l->userdata == userdata &&
            l->capture == (capture != 0) && !strcmp(l->type, type))
            return 1;
    LiteEventListener *l = (LiteEventListener *)calloc(1, sizeof(*l));
    if (!l)
        return 0;
    l->type = strdup(type);
    if (!l->type) {
        free(l);
        return 0;
    }
    l->callback = cb;
    l->userdata = userdata;
    l->capture = capture != 0;
    l->once = once != 0;
    LiteEventListener **tail = &node->listeners;
    while (*tail)
        tail = &(*tail)->next;
    *tail = l;
    return 1;
}
int dom_remove_event_listener(Node *node, const char *type, LiteEventCallback cb, void *userdata,
                              int capture) {
    if (!node || !type || !cb)
        return 0;
    int removed = 0;
    for (LiteEventListener *l = node->listeners; l; l = l->next)
        if (!l->removed && l->callback == cb && l->userdata == userdata &&
            l->capture == (capture != 0) && !strcmp(l->type, type)) {
            l->removed = 1;
            removed = 1;
        }
    return removed;
}
static void invoke_event_listeners(Node *node, LiteEvent *event, int capture, int phase) {
    event->current_target = node;
    event->phase = phase;
    event->immediate_stopped = 0;
    node->dispatch_depth++;
    LiteEventListener *l = node->listeners;
    while (l) {
        LiteEventListener *next = l->next;
        if (!l->removed && l->capture == (capture != 0) && !strcmp(l->type, event->type)) {
            if (l->once)
                l->removed = 1;
            l->callback(event, l->userdata);
            if (event->immediate_stopped)
                break;
        }
        l = next;
    }
    if (node->dispatch_depth)
        node->dispatch_depth--;
    if (!node->dispatch_depth)
        cleanup_listeners(node);
}
int dom_dispatch_event(Node *target, LiteEvent *event) {
    if (!target || !event || !event->type || !*event->type)
        return 0;
    Node *path[256];
    size_t count = 0;
    for (Node *p = target->parent; p && count < 256; p = p->parent)
        path[count++] = p;
    event->target = target;
    event->current_target = NULL;
    event->default_prevented = 0;
    event->propagation_stopped = 0;
    event->immediate_stopped = 0;
    event->phase = 0;
    for (size_t i = count; i > 0; i--) {
        invoke_event_listeners(path[i - 1], event, 1, 1);
        if (event->propagation_stopped) {
            event->current_target = NULL;
            event->phase = 0;
            return !event->default_prevented;
        }
    }
    invoke_event_listeners(target, event, 1, 2);
    if (!event->immediate_stopped)
        invoke_event_listeners(target, event, 0, 2);
    if (event->bubbles && !event->propagation_stopped) {
        for (size_t i = 0; i < count; i++) {
            invoke_event_listeners(path[i], event, 0, 3);
            if (event->propagation_stopped)
                break;
        }
    }
    event->current_target = NULL;
    event->phase = 0;
    return !event->default_prevented;
}

void lite_event_prevent_default(LiteEvent *event) {
    if (event && event->cancelable)
        event->default_prevented = 1;
}
void lite_event_stop_propagation(LiteEvent *event) {
    if (event)
        event->propagation_stopped = 1;
}
void lite_event_stop_immediate_propagation(LiteEvent *event) {
    if (event) {
        event->immediate_stopped = 1;
        event->propagation_stopped = 1;
    }
}
