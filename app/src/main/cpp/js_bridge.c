#include "lite_engine.h"
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#ifdef LITE_WITH_QUICKJS
#include "quickjs.h"

static JSClassID lite_node_class_id;
static int lite_node_class_ready;
static Node *lite_document_root;
static JSValue wrap_node(JSContext *ctx, Node *node);
static Node *unwrap_node(JSContext *ctx, JSValueConst value) {
    return JS_GetOpaque(value, lite_node_class_id);
}
static JSValue node_get_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    if (!n)
        return JS_ThrowTypeError(ctx, "Invalid Node");
    char *text = dom_text_content(n);
    JSValue out = JS_NewString(ctx, text ? text : "");
    free(text);
    return out;
}
static JSValue node_set_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "setter expects a value");
    JSValueConst value = argv[0];
    Node *n = unwrap_node(ctx, self);
    if (!n)
        return JS_ThrowTypeError(ctx, "Invalid Node");
    const char *s = JS_ToCString(ctx, value);
    if (!s)
        return JS_EXCEPTION;
    dom_set_text_content(n, s);
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}
static JSValue node_get_tag(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return JS_NewString(ctx, n && n->tag ? n->tag : "");
}
static JSValue node_get_id(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return JS_NewString(ctx, n && n->id ? n->id : "");
}
static JSValue node_set_id(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "setter expects a value");
    JSValueConst v = argv[0];
    Node *n = unwrap_node(ctx, self);
    const char *s = JS_ToCString(ctx, v);
    if (!n || !s) {
        if (s)
            JS_FreeCString(ctx, s);
        return JS_EXCEPTION;
    }
    dom_set_attribute(n, "id", s);
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}
static JSValue node_get_class(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return JS_NewString(ctx, n && n->cls ? n->cls : "");
}
static JSValue node_set_class(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "setter expects a value");
    JSValueConst v = argv[0];
    Node *n = unwrap_node(ctx, self);
    const char *s = JS_ToCString(ctx, v);
    if (!n || !s) {
        if (s)
            JS_FreeCString(ctx, s);
        return JS_EXCEPTION;
    }
    dom_set_attribute(n, "class", s);
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}
static JSValue node_get_parent(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return n && n->parent ? wrap_node(ctx, n->parent) : JS_NULL;
}
static JSValue node_get_first(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return n && n->first ? wrap_node(ctx, n->first) : JS_NULL;
}
static JSValue node_get_next(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;
    (void)argv;
    Node *n = unwrap_node(ctx, self);
    return n && n->next ? wrap_node(ctx, n->next) : JS_NULL;
}
static JSValue node_append(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *p = unwrap_node(ctx, self), *c = argc ? unwrap_node(ctx, argv[0]) : NULL;
    if (!p || !c)
        return JS_ThrowTypeError(ctx, "appendChild expects a Node");
    if (c->parent)
        dom_remove_child(c->parent, c);
    if (!dom_append_child(p, c))
        return JS_ThrowTypeError(ctx, "Cannot append this Node");
    return wrap_node(ctx, c);
}
static JSValue node_remove(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *p = unwrap_node(ctx, self), *c = argc ? unwrap_node(ctx, argv[0]) : NULL;
    if (!p || !c)
        return JS_ThrowTypeError(ctx, "removeChild expects a Node");
    if (!dom_remove_child(p, c))
        return JS_ThrowTypeError(ctx, "Node is not a child");
    return wrap_node(ctx, c);
}
static JSValue node_get_attr(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self);
    if (!n || argc < 1)
        return JS_ThrowTypeError(ctx, "getAttribute expects a name");
    const char *k = JS_ToCString(ctx, argv[0]);
    if (!k)
        return JS_EXCEPTION;
    const char *v = dom_get_attribute(n, k);
    JSValue out = v ? JS_NewString(ctx, v) : JS_NULL;
    JS_FreeCString(ctx, k);
    return out;
}
static JSValue node_set_attr(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self);
    if (!n || argc < 2)
        return JS_ThrowTypeError(ctx, "setAttribute expects name and value");
    const char *k = JS_ToCString(ctx, argv[0]), *v = JS_ToCString(ctx, argv[1]);
    if (!k || !v) {
        if (k)
            JS_FreeCString(ctx, k);
        if (v)
            JS_FreeCString(ctx, v);
        return JS_EXCEPTION;
    }
    dom_set_attribute(n, k, v);
    JS_FreeCString(ctx, k);
    JS_FreeCString(ctx, v);
    return JS_UNDEFINED;
}
static JSValue node_query(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self);
    if (!n || argc < 1)
        return JS_ThrowTypeError(ctx, "querySelector expects a selector");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *found = dom_query_selector(n, s);
    JS_FreeCString(ctx, s);
    return found ? wrap_node(ctx, found) : JS_NULL;
}
static JSValue node_query_all(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self);
    if (!n || argc < 1)
        return JS_ThrowTypeError(ctx, "querySelectorAll expects a selector");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *items[512];
    size_t count = dom_query_selector_all(n, s, items, 512);
    JS_FreeCString(ctx, s);
    JSValue array = JS_NewArray(ctx);
    for (size_t i = 0; i < count; i++)
        JS_SetPropertyUint32(ctx, array, (uint32_t)i, wrap_node(ctx, items[i]));
    return array;
}
static JSValue wrap_node(JSContext *ctx, Node *node) {
    if (!node)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, lite_node_class_id);
    if (JS_IsException(obj))
        return obj;
    JS_SetOpaque(obj, node);
    return obj;
}
static JSValue document_get_id(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self;
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "getElementById expects an id");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *n = dom_get_element_by_id(lite_document_root, s);
    JS_FreeCString(ctx, s);
    return n ? wrap_node(ctx, n) : JS_NULL;
}
static JSValue document_query(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self;
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "querySelector expects a selector");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *n = dom_query_selector(lite_document_root, s);
    JS_FreeCString(ctx, s);
    return n ? wrap_node(ctx, n) : JS_NULL;
}
static JSValue document_query_all(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self;
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "querySelectorAll expects a selector");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *items[512];
    size_t count = dom_query_selector_all(lite_document_root, s, items, 512);
    JS_FreeCString(ctx, s);
    JSValue array = JS_NewArray(ctx);
    for (size_t i = 0; i < count; i++)
        JS_SetPropertyUint32(ctx, array, (uint32_t)i, wrap_node(ctx, items[i]));
    return array;
}
static JSValue document_create_element(JSContext *ctx, JSValueConst self, int argc,
                                       JSValueConst *argv) {
    (void)self;
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "createElement expects a tag");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *n = dom_create_element(s);
    JS_FreeCString(ctx, s);
    return n ? wrap_node(ctx, n) : JS_EXCEPTION;
}
static JSValue document_create_text(JSContext *ctx, JSValueConst self, int argc,
                                    JSValueConst *argv) {
    (void)self;
    if (argc < 1)
        return JS_ThrowTypeError(ctx, "createTextNode expects text");
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    Node *n = dom_create_text_node(s);
    JS_FreeCString(ctx, s);
    return n ? wrap_node(ctx, n) : JS_EXCEPTION;
}
static JSClassDef node_class = {"LiteNode", NULL, NULL, NULL, NULL};
int lite_js_bind_dom(void *opaque_ctx, Node *root) {
    JSContext *ctx = (JSContext *)opaque_ctx;
    if (!ctx || !root)
        return 0;
    lite_document_root = root;
    JSRuntime *rt = JS_GetRuntime(ctx);
    if (!lite_node_class_ready) {
        lite_node_class_id = JS_NewClassID(rt, &lite_node_class_id);
        if (!lite_node_class_id)
            return 0;
        lite_node_class_ready = 1;
    }
    if (JS_NewClass(rt, lite_node_class_id, &node_class) < 0)
        return 0;
    JSValue proto = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, proto, "appendChild",
                      JS_NewCFunction(ctx, node_append, "appendChild", 1));
    JS_SetPropertyStr(ctx, proto, "removeChild",
                      JS_NewCFunction(ctx, node_remove, "removeChild", 1));
    JS_SetPropertyStr(ctx, proto, "getAttribute",
                      JS_NewCFunction(ctx, node_get_attr, "getAttribute", 1));
    JS_SetPropertyStr(ctx, proto, "setAttribute",
                      JS_NewCFunction(ctx, node_set_attr, "setAttribute", 2));
    JS_SetPropertyStr(ctx, proto, "querySelector",
                      JS_NewCFunction(ctx, node_query, "querySelector", 1));
    JS_SetPropertyStr(ctx, proto, "querySelectorAll",
                      JS_NewCFunction(ctx, node_query_all, "querySelectorAll", 1));
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "textContent"),
        JS_NewCFunction(ctx, node_get_text, "get textContent", 0),
        JS_NewCFunction(ctx, node_set_text, "set textContent", 1),
        JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "tagName"),
        JS_NewCFunction(ctx, node_get_tag, "get tagName", 0), JS_UNDEFINED,
        JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx, proto, JS_NewAtom(ctx, "id"),
                            JS_NewCFunction(ctx, node_get_id, "get id", 0),
                            JS_NewCFunction(ctx, node_set_id, "set id", 1),
                            JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "className"),
        JS_NewCFunction(ctx, node_get_class, "get className", 0),
        JS_NewCFunction(ctx, node_set_class, "set className", 1),
        JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "parentNode"),
        JS_NewCFunction(ctx, node_get_parent, "get parentNode", 0),
        JS_UNDEFINED, JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "firstChild"),
        JS_NewCFunction(ctx, node_get_first, "get firstChild", 0),
        JS_UNDEFINED, JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(
        ctx, proto, JS_NewAtom(ctx, "nextSibling"),
        JS_NewCFunction(ctx, node_get_next, "get nextSibling", 0),
        JS_UNDEFINED, JS_PROP_CONFIGURABLE);
    JS_SetClassProto(ctx, lite_node_class_id, proto);
    JSValue doc = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, doc, "getElementById",
                      JS_NewCFunction(ctx, document_get_id, "getElementById", 1));
    JS_SetPropertyStr(ctx, doc, "querySelector",
                      JS_NewCFunction(ctx, document_query, "querySelector", 1));
    JS_SetPropertyStr(ctx, doc, "querySelectorAll",
                      JS_NewCFunction(ctx, document_query_all, "querySelectorAll", 1));
    JS_SetPropertyStr(ctx, doc, "createElement",
                      JS_NewCFunction(ctx, document_create_element, "createElement", 1));
    JS_SetPropertyStr(ctx, doc, "createTextNode",
                      JS_NewCFunction(ctx, document_create_text, "createTextNode", 1));
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "document", doc);
    JS_FreeValue(ctx, global);
    return 1;
}
#else
int lite_js_bind_dom(void *opaque_ctx, Node *root) {
    (void)opaque_ctx;
    (void)root;
    return 0;
}
#endif

JNIEXPORT jboolean JNICALL Java_id_litebrowser_MainActivity_nativeHasJavaScript(JNIEnv *env,
                                                                                jobject thiz) {
    (void)env;
    (void)thiz;
#ifdef LITE_WITH_QUICKJS
    return JNI_TRUE;
#else
    return JNI_FALSE;
#endif
}
JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeEvaluateJavaScript(
    JNIEnv *env, jobject thiz, jstring source) {
    (void)thiz;
#ifdef LITE_WITH_QUICKJS
    const char *src = (*env)->GetStringUTFChars(env, source, 0);
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    Node *root = dom_parse("");
    lite_js_bind_dom(ctx, root);
    JSValue v = JS_Eval(ctx, src, strlen(src), "<page>", JS_EVAL_TYPE_GLOBAL);
    const char *out = JS_ToCString(ctx, v);
    jstring result = (*env)->NewStringUTF(env, out ? out : "");
    if (out)
        JS_FreeCString(ctx, out);
    JS_FreeValue(ctx, v);
    JS_RunGC(rt);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    dom_free(root);
    (*env)->ReleaseStringUTFChars(env, source, src);
    return result;
#else
    (void)source;
    return (*env)->NewStringUTF(env, "JavaScript runtime is not bundled in this build.");
#endif
}

JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeEvaluateJavaScriptForHtml(
    JNIEnv *env, jobject thiz, jstring html, jstring source) {
    (void)thiz;
#ifdef LITE_WITH_QUICKJS
    const char *markup = (*env)->GetStringUTFChars(env, html, 0);
    const char *src = (*env)->GetStringUTFChars(env, source, 0);
    Node *root = dom_parse(markup ? markup : "");
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    lite_js_bind_dom(ctx, root);
    JSValue value = JS_Eval(ctx, src, strlen(src), "<page>", JS_EVAL_TYPE_GLOBAL);
    const char *out = JS_ToCString(ctx, value);
    jstring result = (*env)->NewStringUTF(env, out ? out : "");
    if (out)
        JS_FreeCString(ctx, out);
    JS_FreeValue(ctx, value);
    JS_RunGC(rt);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    dom_free(root);
    if (markup)
        (*env)->ReleaseStringUTFChars(env, html, markup);
    if (src)
        (*env)->ReleaseStringUTFChars(env, source, src);
    return result;
#else
    (void)html;
    (void)source;
    return (*env)->NewStringUTF(env, "JavaScript runtime is not bundled in this build.");
#endif
}
