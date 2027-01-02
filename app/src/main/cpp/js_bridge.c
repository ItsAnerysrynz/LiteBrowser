#include "lite_engine.h"
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef LITE_WITH_QUICKJS
#include "quickjs.h"

#define LITE_JS_MEMORY_LIMIT (32u * 1024u * 1024u)
#define LITE_JS_SOURCE_LIMIT (2u * 1024u * 1024u)
#define LITE_HTML_INPUT_LIMIT (8u * 1024u * 1024u)
#define LITE_JS_EXECUTION_NS (1500LL * 1000LL * 1000LL)

static int64_t js_deadline_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec + LITE_JS_EXECUTION_NS;
}

static int js_interrupt(JSRuntime *rt, void *opaque) {
    (void)rt;
    const int64_t deadline = *(const int64_t *)opaque;
    struct timespec ts;
    if (deadline <= 0 || clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 1;
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec >= deadline;
}

static JSRuntime *lite_new_js_runtime(int64_t *deadline) {
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) return NULL;
    JS_SetMemoryLimit(rt, LITE_JS_MEMORY_LIMIT);
    JS_SetMaxStackSize(rt, 512u * 1024u);
    *deadline = js_deadline_ns();
    JS_SetInterruptHandler(rt, js_interrupt, deadline);
    return rt;
}

typedef struct JsListener {
    Node *node;
    JSContext *ctx;
    JSValue callback;
    char *type;
    int capture;
    struct JsListener *next;
} JsListener;
static JSClassID node_class_id;
static JSClassID event_class_id;
static Node *document_root;
static size_t created_node_count;
static JsListener *active_listeners;
static JSValue wrap_node(JSContext *ctx, Node *node);
static Node *unwrap_node(JSContext *ctx, JSValueConst value) { return JS_GetOpaque(value, node_class_id); }
static JSValue node_text_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self);
    char *s = n ? dom_text_content(n) : NULL; JSValue v = JS_NewString(ctx, s ? s : ""); free(s); return v;
}
static JSValue node_text_set(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || !argc) return JS_ThrowTypeError(ctx, "textContent requires a value");
    const char *s = JS_ToCString(ctx, argv[0]); if (!s) return JS_EXCEPTION;
    dom_set_text_content(n, s); JS_FreeCString(ctx, s); return JS_UNDEFINED;
}
static JSValue node_inner_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); char *s = n ? dom_serialize(n) : NULL;
    if (s) { char *a = strchr(s, '>'); char *b = strrchr(s, '<'); if (a && b && b > a) { JSValue v = JS_NewStringLen(ctx, a + 1, (size_t)(b - a - 1)); free(s); return v; } }
    JSValue v = JS_NewString(ctx, ""); free(s); return v;
}
static JSValue node_inner_set(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || !argc) return JS_ThrowTypeError(ctx, "innerHTML requires a value");
    const char *s = JS_ToCString(ctx, argv[0]); if (!s) return JS_EXCEPTION;
    Node *fragment = dom_parse(s); if (!fragment) { JS_FreeCString(ctx, s); return JS_EXCEPTION; }
    Node *c = n->first; while (c) { Node *next = c->next; dom_remove_child(n, c); dom_free(c); c = next; }
    c = fragment->first; while (c) { Node *next = c->next; dom_remove_child(fragment, c); dom_append_child(n, c); c = next; }
    dom_free(fragment); JS_FreeCString(ctx, s); return JS_UNDEFINED;
}
static JSValue node_tag_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return JS_NewString(ctx, n && n->tag ? n->tag : "");
}
static JSValue node_id_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return JS_NewString(ctx, n && n->id ? n->id : "");
}
static JSValue node_id_set(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || !argc) return JS_ThrowTypeError(ctx, "id requires a value");
    const char *s = JS_ToCString(ctx, argv[0]); if (!s) return JS_EXCEPTION; dom_set_attribute(n, "id", s); JS_FreeCString(ctx, s); return JS_UNDEFINED;
}
static JSValue node_class_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return JS_NewString(ctx, n && n->cls ? n->cls : "");
}
static JSValue node_class_set(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || !argc) return JS_ThrowTypeError(ctx, "className requires a value");
    const char *s = JS_ToCString(ctx, argv[0]); if (!s) return JS_EXCEPTION; dom_set_attribute(n, "class", s); JS_FreeCString(ctx, s); return JS_UNDEFINED;
}
static JSValue node_parent_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return n && n->parent ? wrap_node(ctx, n->parent) : JS_NULL;
}
static JSValue node_first_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return n && n->first ? wrap_node(ctx, n->first) : JS_NULL;
}
static JSValue node_next_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv; Node *n = unwrap_node(ctx, self); return n && n->next ? wrap_node(ctx, n->next) : JS_NULL;
}
static JSValue node_append(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *p = unwrap_node(ctx, self), *c = argc ? unwrap_node(ctx, argv[0]) : NULL;
    if (!p || !c) return JS_ThrowTypeError(ctx, "appendChild expects a Node");
    if (c->parent) dom_remove_child(c->parent, c);
    if (!dom_append_child(p, c)) return JS_ThrowTypeError(ctx, "Cannot append Node"); return wrap_node(ctx, c);
}
static JSValue node_remove(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *p = unwrap_node(ctx, self), *c = argc ? unwrap_node(ctx, argv[0]) : NULL;
    if (!p || !c || !dom_remove_child(p, c)) return JS_ThrowTypeError(ctx, "Node is not a child"); return wrap_node(ctx, c);
}
static JSValue node_insert(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *p = unwrap_node(ctx, self), *c = argc ? unwrap_node(ctx, argv[0]) : NULL, *before = argc > 1 ? unwrap_node(ctx, argv[1]) : NULL;
    if (!p || !c) return JS_ThrowTypeError(ctx, "insertBefore expects a Node");
    if (!before) return node_append(ctx, self, 1, argv);
    if (before->parent != p) return JS_ThrowTypeError(ctx, "Reference node is not a child");
    if (c->parent) dom_remove_child(c->parent, c);
    if (!dom_append_child(p, c)) return JS_ThrowTypeError(ctx, "Cannot insert Node");
    dom_remove_child(p, c); Node **link = &p->first; while (*link && *link != before) link = &(*link)->next;
    if (!*link) return JS_ThrowTypeError(ctx, "Reference node is not a child"); c->next = before; c->parent = p; *link = c; if (p->last == before) p->last = before; return wrap_node(ctx, c);
}
static JSValue node_get_attr(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || !argc) return JS_ThrowTypeError(ctx, "getAttribute expects a name");
    const char *k = JS_ToCString(ctx, argv[0]); if (!k) return JS_EXCEPTION; const char *v = dom_get_attribute(n, k);
    JSValue out = v ? JS_NewString(ctx, v) : JS_NULL; JS_FreeCString(ctx, k); return out;
}
static JSValue node_set_attr(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx, self); if (!n || argc < 2) return JS_ThrowTypeError(ctx, "setAttribute expects name and value");
    const char *k = JS_ToCString(ctx, argv[0]), *v = JS_ToCString(ctx, argv[1]); if (!k || !v) { if (k) JS_FreeCString(ctx,k); if(v) JS_FreeCString(ctx,v); return JS_EXCEPTION; }
    dom_set_attribute(n,k,v); JS_FreeCString(ctx,k); JS_FreeCString(ctx,v); return JS_UNDEFINED;
}
static JSValue node_remove_attr(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n = unwrap_node(ctx,self); if (!n || !argc) return JS_ThrowTypeError(ctx,"removeAttribute expects a name");
    const char *k=JS_ToCString(ctx,argv[0]); if(!k)return JS_EXCEPTION; dom_remove_attribute(n,k); JS_FreeCString(ctx,k); return JS_UNDEFINED;
}
static JSValue node_query(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n=unwrap_node(ctx,self); if(!n||!argc)return JS_ThrowTypeError(ctx,"querySelector expects selector");
    const char *s=JS_ToCString(ctx,argv[0]); if(!s)return JS_EXCEPTION; Node *found=dom_query_selector(n,s); JS_FreeCString(ctx,s); return found?wrap_node(ctx,found):JS_NULL;
}
static JSValue node_query_all(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n=unwrap_node(ctx,self); if(!n||!argc)return JS_ThrowTypeError(ctx,"querySelectorAll expects selector");
    const char *s=JS_ToCString(ctx,argv[0]); if(!s)return JS_EXCEPTION; Node *items[512]; size_t count=dom_query_selector_all(n,s,items,512); JS_FreeCString(ctx,s);
    JSValue a=JS_NewArray(ctx); for(size_t i=0;i<count;i++) JS_SetPropertyUint32(ctx,a,(uint32_t)i,wrap_node(ctx,items[i])); return a;
}
static void invoke_js_listener(LiteEvent *event, void *userdata) {
    JsListener *l = userdata; if (!l || !l->ctx) return;
    JSContext *ctx=l->ctx; JSValue obj=JS_NewObjectClass(ctx,event_class_id); JS_SetOpaque(obj,event);
    JS_SetPropertyStr(ctx,obj,"type",JS_NewString(ctx,event->type));
    JS_SetPropertyStr(ctx,obj,"bubbles",JS_NewBool(ctx,event->bubbles));
    JS_SetPropertyStr(ctx,obj,"cancelable",JS_NewBool(ctx,event->cancelable));
    JS_SetPropertyStr(ctx,obj,"defaultPrevented",JS_NewBool(ctx,event->default_prevented));
    JS_SetPropertyStr(ctx,obj,"target",wrap_node(ctx,event->target));
    JS_SetPropertyStr(ctx,obj,"currentTarget",wrap_node(ctx,event->current_target));
    JSValue result=JS_Call(ctx,l->callback,JS_UNDEFINED,1,(JSValueConst *)&obj);
    if(JS_IsException(result)) { JSValue ex=JS_GetException(ctx); JS_FreeValue(ctx,ex); }
    JS_FreeValue(ctx,result); JS_FreeValue(ctx,obj);
}
static JSValue node_add_listener(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n=unwrap_node(ctx,self); if(!n||argc<2||!JS_IsFunction(ctx,argv[1])) return JS_ThrowTypeError(ctx,"addEventListener expects type and callback");
    const char *type=JS_ToCString(ctx,argv[0]); if(!type)return JS_EXCEPTION;
    int capture=0,once=0; if(argc>2&&JS_IsObject(argv[2])) { JSValue v=JS_GetPropertyStr(ctx,argv[2],"capture"); capture=JS_ToBool(ctx,v); JS_FreeValue(ctx,v); v=JS_GetPropertyStr(ctx,argv[2],"once"); once=JS_ToBool(ctx,v); JS_FreeValue(ctx,v); } else if(argc>2) capture=JS_ToBool(ctx,argv[2]);
    JsListener *l=calloc(1,sizeof(*l)); if(!l){JS_FreeCString(ctx,type);return JS_ThrowOutOfMemory(ctx);} l->node=n;l->ctx=ctx;l->callback=JS_DupValue(ctx,argv[1]);l->type=strdup(type);l->capture=capture;
    l->next=active_listeners;active_listeners=l;
    if(!dom_add_event_listener(n,type,invoke_js_listener,l,capture,once)){JS_FreeValue(ctx,l->callback);free(l->type);free(l);JS_FreeCString(ctx,type);return JS_ThrowInternalError(ctx,"Unable to add listener");}
    JS_FreeCString(ctx,type);return JS_UNDEFINED;
}
static JSValue node_remove_listener(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node *n=unwrap_node(ctx,self); if(!n||argc<2)return JS_UNDEFINED; const char *type=JS_ToCString(ctx,argv[0]);if(!type)return JS_EXCEPTION;
    int capture=argc>2?JS_ToBool(ctx,argv[2]):0; for(JsListener*l=active_listeners;l;l=l->next)if(l->node==n&&l->capture==capture&&!strcmp(l->type,type)&&JS_IsStrictEqual(ctx,l->callback,argv[1]))dom_remove_event_listener(n,type,invoke_js_listener,l,capture);
    JS_FreeCString(ctx,type);return JS_UNDEFINED;
}
static JSValue console_noop(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) { (void)ctx; (void)self; (void)argc; (void)argv; return JS_UNDEFINED; }
static JSValue storage_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if (!argc) return JS_NULL; const char *key=JS_ToCString(ctx,argv[0]); if(!key)return JS_EXCEPTION;
    JSValue value=JS_GetPropertyStr(ctx,self,key); JS_FreeCString(ctx,key);
    if(JS_IsUndefined(value)) { JS_FreeValue(ctx,value); return JS_NULL; } return JS_ToString(ctx,value);
}
static JSValue storage_set(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if(argc<2)return JS_UNDEFINED;const char*key=JS_ToCString(ctx,argv[0]);if(!key)return JS_EXCEPTION;
    JSValue value=JS_ToString(ctx,argv[1]);JS_SetPropertyStr(ctx,(JSValue)self,key,value);JS_FreeCString(ctx,key);return JS_UNDEFINED;
}
static JSValue storage_remove(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if(!argc)return JS_UNDEFINED;const char*key=JS_ToCString(ctx,argv[0]);if(!key)return JS_EXCEPTION;JSAtom atom=JS_NewAtom(ctx,key);JS_DeleteProperty(ctx,(JSValue)self,atom,0);JS_FreeAtom(ctx,atom);JS_FreeCString(ctx,key);return JS_UNDEFINED;
}
static JSValue storage_clear(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;(void)argv;JSPropertyEnum *props=NULL;uint32_t count=0;if(JS_GetOwnPropertyNames(ctx,&props,&count,self,JS_GPN_STRING_MASK|JS_GPN_ENUM_ONLY)>=0){for(uint32_t i=0;i<count;i++){JS_DeleteProperty(ctx,(JSValue)self,props[i].atom,0);JS_FreeAtom(ctx,props[i].atom);}js_free(ctx,props);}return JS_UNDEFINED;
}
static JSValue event_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; if (!argc) return JS_ThrowTypeError(ctx, "Event type is required");
    const char *type=JS_ToCString(ctx,argv[0]); if(!type)return JS_EXCEPTION;
    JSValue obj=JS_NewObject(ctx); JS_SetPropertyStr(ctx,obj,"type",JS_NewString(ctx,type)); JS_FreeCString(ctx,type);
    int bubbles=0,cancelable=0;if(argc>1&&JS_IsObject(argv[1])){JSValue v=JS_GetPropertyStr(ctx,argv[1],"bubbles");bubbles=JS_ToBool(ctx,v);JS_FreeValue(ctx,v);v=JS_GetPropertyStr(ctx,argv[1],"cancelable");cancelable=JS_ToBool(ctx,v);JS_FreeValue(ctx,v);}
    JS_SetPropertyStr(ctx,obj,"bubbles",JS_NewBool(ctx,bubbles));JS_SetPropertyStr(ctx,obj,"cancelable",JS_NewBool(ctx,cancelable));JS_SetPropertyStr(ctx,obj,"defaultPrevented",JS_NewBool(ctx,0));return obj;
}
static JSValue event_prevent(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc;(void)argv; LiteEvent *e=JS_GetOpaque(self,event_class_id);if(e){lite_event_prevent_default(e);JS_SetPropertyStr(ctx,(JSValue)self,"defaultPrevented",JS_NewBool(ctx,e->default_prevented));}return JS_UNDEFINED;
}
static JSValue event_stop(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)ctx;(void)argc;(void)argv;LiteEvent *e=JS_GetOpaque(self,event_class_id);if(e)lite_event_stop_propagation(e);return JS_UNDEFINED;
}
static JSValue event_stop_immediate(JSContext *ctx,JSValueConst self,int argc,JSValueConst*argv){(void)ctx;(void)argc;(void)argv;LiteEvent*e=JS_GetOpaque(self,event_class_id);if(e)lite_event_stop_immediate_propagation(e);return JS_UNDEFINED;}
static JSValue node_dispatch(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    Node*n=unwrap_node(ctx,self);if(!n||!argc||!JS_IsObject(argv[0]))return JS_ThrowTypeError(ctx,"dispatchEvent expects an Event");
    JSValue t=JS_GetPropertyStr(ctx,argv[0],"type");const char*type=JS_ToCString(ctx,t);if(!type){JS_FreeValue(ctx,t);return JS_EXCEPTION;}
    JSValue b=JS_GetPropertyStr(ctx,argv[0],"bubbles"),c=JS_GetPropertyStr(ctx,argv[0],"cancelable");LiteEvent e={0};e.type=type;e.bubbles=JS_ToBool(ctx,b);e.cancelable=JS_ToBool(ctx,c);
    int ok=dom_dispatch_event(n,&e);JS_FreeValue(ctx,b);JS_FreeValue(ctx,c);JS_FreeCString(ctx,type);return JS_NewBool(ctx,ok);
}
static JSValue root_dispatch(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;JSValue root=wrap_node(ctx,document_root);JSValue result=node_dispatch(ctx,root,argc,argv);JS_FreeValue(ctx,root);return result;}
static JSValue wrap_node(JSContext *ctx, Node *node) {
    if(!node)return JS_NULL;JSValue o=JS_NewObjectClass(ctx,node_class_id);if(JS_IsException(o))return o;JS_SetOpaque(o,node);return o;
}
static JSValue root_add_listener(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;JSValue root=wrap_node(ctx,document_root);JSValue result=node_add_listener(ctx,root,argc,argv);JS_FreeValue(ctx,root);return result;}
static JSValue root_remove_listener(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;JSValue root=wrap_node(ctx,document_root);JSValue result=node_remove_listener(ctx,root,argc,argv);JS_FreeValue(ctx,root);return result;}
static JSValue root_dispatch(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv);
static JSValue document_body(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;(void)argc;(void)argv;Node*n=dom_query_selector(document_root,"body");return n?wrap_node(ctx,n):JS_NULL;}
static JSValue document_element(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;(void)argc;(void)argv;Node*n=dom_query_selector(document_root,"html");return n?wrap_node(ctx,n):JS_NULL;}
static JSValue document_ready(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;(void)argc;(void)argv;return JS_NewString(ctx,"complete");}
static JSValue document_by_id(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;if(!argc)return JS_ThrowTypeError(ctx,"id required");const char*s=JS_ToCString(ctx,argv[0]);if(!s)return JS_EXCEPTION;Node*n=dom_get_element_by_id(document_root,s);JS_FreeCString(ctx,s);return n?wrap_node(ctx,n):JS_NULL;}
static JSValue document_query(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;if(!argc)return JS_ThrowTypeError(ctx,"selector required");const char*s=JS_ToCString(ctx,argv[0]);if(!s)return JS_EXCEPTION;Node*n=dom_query_selector(document_root,s);JS_FreeCString(ctx,s);return n?wrap_node(ctx,n):JS_NULL;}
static JSValue document_all(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;if(!argc)return JS_ThrowTypeError(ctx,"selector required");const char*s=JS_ToCString(ctx,argv[0]);if(!s)return JS_EXCEPTION;Node*items[512];size_t count=dom_query_selector_all(document_root,s,items,512);JS_FreeCString(ctx,s);JSValue a=JS_NewArray(ctx);for(size_t i=0;i<count;i++)JS_SetPropertyUint32(ctx,a,(uint32_t)i,wrap_node(ctx,items[i]));return a;}
static JSValue document_create(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;if(!argc)return JS_ThrowTypeError(ctx,"tag required");if(created_node_count>=50000u)return JS_ThrowRangeError(ctx,"DOM node limit exceeded");const char*s=JS_ToCString(ctx,argv[0]);if(!s)return JS_EXCEPTION;Node*n=dom_create_element(s);JS_FreeCString(ctx,s);if(n)created_node_count++;return n?wrap_node(ctx,n):JS_EXCEPTION;}
static JSValue document_text(JSContext*ctx,JSValueConst self,int argc,JSValueConst*argv){(void)self;if(!argc)return JS_ThrowTypeError(ctx,"text required");if(created_node_count>=50000u)return JS_ThrowRangeError(ctx,"DOM node limit exceeded");const char*s=JS_ToCString(ctx,argv[0]);if(!s)return JS_EXCEPTION;Node*n=dom_create_text_node(s);JS_FreeCString(ctx,s);if(n)created_node_count++;return n?wrap_node(ctx,n):JS_EXCEPTION;}
static JSClassDef node_class={"LiteNode",NULL,NULL,NULL,NULL};
static JSClassDef event_class={"LiteEvent",NULL,NULL,NULL,NULL};
int lite_js_bind_dom(void *opaque_ctx,Node*root){
    JSContext*ctx=opaque_ctx;if(!ctx||!root)return 0;document_root=root;JSRuntime*rt=JS_GetRuntime(ctx);
    JS_NewClassID(rt,&node_class_id);JS_NewClass(rt,node_class_id,&node_class);JS_NewClassID(rt,&event_class_id);JS_NewClass(rt,event_class_id,&event_class);
    JSValue proto=JS_NewObject(ctx);
#define METHOD(name,fn,argc) JS_SetPropertyStr(ctx,proto,name,JS_NewCFunction(ctx,fn,name,argc))
    METHOD("appendChild",node_append,1);METHOD("removeChild",node_remove,1);METHOD("insertBefore",node_insert,2);
    METHOD("getAttribute",node_get_attr,1);METHOD("setAttribute",node_set_attr,2);METHOD("removeAttribute",node_remove_attr,1);
    METHOD("querySelector",node_query,1);METHOD("querySelectorAll",node_query_all,1);
    METHOD("addEventListener",node_add_listener,3);METHOD("removeEventListener",node_remove_listener,3);METHOD("dispatchEvent",node_dispatch,1);
#undef METHOD
#define ACCESS(name,get,set) JS_DefinePropertyGetSet(ctx,proto,JS_NewAtom(ctx,name),JS_NewCFunction(ctx,get,"get " name,0),JS_NewCFunction(ctx,set,"set " name,1),JS_PROP_CONFIGURABLE)
    ACCESS("textContent",node_text_get,node_text_set);ACCESS("innerHTML",node_inner_get,node_inner_set);ACCESS("id",node_id_get,node_id_set);ACCESS("className",node_class_get,node_class_set);
#undef ACCESS
    JS_DefinePropertyGetSet(ctx,proto,JS_NewAtom(ctx,"tagName"),JS_NewCFunction(ctx,node_tag_get,"get tagName",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx,proto,JS_NewAtom(ctx,"parentNode"),JS_NewCFunction(ctx,node_parent_get,"get parentNode",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx,proto,JS_NewAtom(ctx,"firstChild"),JS_NewCFunction(ctx,node_first_get,"get firstChild",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx,proto,JS_NewAtom(ctx,"nextSibling"),JS_NewCFunction(ctx,node_next_get,"get nextSibling",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_SetClassProto(ctx,node_class_id,proto);
    JSValue event_proto=JS_NewObject(ctx);JS_SetPropertyStr(ctx,event_proto,"preventDefault",JS_NewCFunction(ctx,event_prevent,"preventDefault",0));JS_SetPropertyStr(ctx,event_proto,"stopPropagation",JS_NewCFunction(ctx,event_stop,"stopPropagation",0));JS_SetPropertyStr(ctx,event_proto,"stopImmediatePropagation",JS_NewCFunction(ctx,event_stop_immediate,"stopImmediatePropagation",0));JS_SetClassProto(ctx,event_class_id,event_proto);
    JSValue doc=JS_NewObject(ctx);JS_SetPropertyStr(ctx,doc,"addEventListener",JS_NewCFunction(ctx,root_add_listener,"addEventListener",3));JS_SetPropertyStr(ctx,doc,"removeEventListener",JS_NewCFunction(ctx,root_remove_listener,"removeEventListener",3));JS_SetPropertyStr(ctx,doc,"dispatchEvent",JS_NewCFunction(ctx,root_dispatch,"dispatchEvent",1));JS_SetPropertyStr(ctx,doc,"getElementById",JS_NewCFunction(ctx,document_by_id,"getElementById",1));JS_SetPropertyStr(ctx,doc,"querySelector",JS_NewCFunction(ctx,document_query,"querySelector",1));JS_SetPropertyStr(ctx,doc,"querySelectorAll",JS_NewCFunction(ctx,document_all,"querySelectorAll",1));JS_SetPropertyStr(ctx,doc,"createElement",JS_NewCFunction(ctx,document_create,"createElement",1));JS_SetPropertyStr(ctx,doc,"createTextNode",JS_NewCFunction(ctx,document_text,"createTextNode",1));
    JS_DefinePropertyGetSet(ctx,doc,JS_NewAtom(ctx,"body"),JS_NewCFunction(ctx,document_body,"get body",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx,doc,JS_NewAtom(ctx,"documentElement"),JS_NewCFunction(ctx,document_element,"get documentElement",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JS_DefinePropertyGetSet(ctx,doc,JS_NewAtom(ctx,"readyState"),JS_NewCFunction(ctx,document_ready,"get readyState",0),JS_UNDEFINED,JS_PROP_CONFIGURABLE);
    JSValue global=JS_GetGlobalObject(ctx);JS_SetPropertyStr(ctx,global,"document",doc);JS_SetPropertyStr(ctx,global,"window",JS_DupValue(ctx,global));JS_SetPropertyStr(ctx,global,"addEventListener",JS_NewCFunction(ctx,root_add_listener,"addEventListener",3));JS_SetPropertyStr(ctx,global,"removeEventListener",JS_NewCFunction(ctx,root_remove_listener,"removeEventListener",3));JS_SetPropertyStr(ctx,global,"dispatchEvent",JS_NewCFunction(ctx,root_dispatch,"dispatchEvent",1));
    JSValue console=JS_NewObject(ctx);const char*methods[]={"log","info","warn","error","debug"};for(size_t i=0;i<5;i++)JS_SetPropertyStr(ctx,console,methods[i],JS_NewCFunction(ctx,console_noop,methods[i],0));JS_SetPropertyStr(ctx,global,"console",console);
    JSValue navigator=JS_NewObject(ctx);JS_SetPropertyStr(ctx,navigator,"userAgent",JS_NewString(ctx,"LiteBrowser/1.0 (Android; Native)"));JS_SetPropertyStr(ctx,navigator,"platform",JS_NewString(ctx,"Android"));JS_SetPropertyStr(ctx,global,"navigator",navigator);
    JSValue event_ctor_func=JS_NewCFunction2(ctx,event_ctor,"Event",2,JS_CFUNC_constructor,0);JS_SetPropertyStr(ctx,global,"Event",event_ctor_func);
    JSValue location=JS_NewObject(ctx);JS_SetPropertyStr(ctx,location,"href",JS_NewString(ctx,"about:blank"));JS_SetPropertyStr(ctx,location,"protocol",JS_NewString(ctx,"about:"));JS_SetPropertyStr(ctx,location,"host",JS_NewString(ctx,""));JS_SetPropertyStr(ctx,global,"location",location);
    JSValue storage=JS_NewObject(ctx);JS_SetPropertyStr(ctx,storage,"getItem",JS_NewCFunction(ctx,storage_get,"getItem",1));JS_SetPropertyStr(ctx,storage,"setItem",JS_NewCFunction(ctx,storage_set,"setItem",2));JS_SetPropertyStr(ctx,storage,"removeItem",JS_NewCFunction(ctx,storage_remove,"removeItem",1));JS_SetPropertyStr(ctx,storage,"clear",JS_NewCFunction(ctx,storage_clear,"clear",0));JS_SetPropertyStr(ctx,global,"localStorage",JS_DupValue(ctx,storage));JS_SetPropertyStr(ctx,global,"sessionStorage",storage);
    JS_FreeValue(ctx,global);return 1;
}
static void free_js_listeners(JSContext*ctx){JsListener*l=active_listeners;while(l){JsListener*n=l->next;if(l->ctx==ctx){JS_FreeValue(ctx,l->callback);free(l->type);free(l);}l=n;}active_listeners=NULL;}
static Node *find_event_target(Node *node,int x,int y) {
    if(!node||node->display_none||node->display==LITE_DISPLAY_NONE||node->visibility==0||
       x<node->x||y<node->y||x>=node->x+node->w||y>=node->y+node->h)return NULL;
    Node *hit=NULL;for(Node *child=node->first;child;child=child->next){Node *candidate=find_event_target(child,x,y);if(candidate)hit=candidate;}
    return hit?hit:node;
}
static jstring dispatch_html_event(JNIEnv*env,jstring html,jstring source,jint width,jfloat x,jfloat y,const char*type){
    const char*markup=(*env)->GetStringUTFChars(env,html,NULL);const char*src=(*env)->GetStringUTFChars(env,source,NULL);
    if(!markup||!src){if(markup)(*env)->ReleaseStringUTFChars(env,html,markup);if(src)(*env)->ReleaseStringUTFChars(env,source,src);return (*env)->NewStringUTF(env,"");}
    if (strlen(markup) > LITE_HTML_INPUT_LIMIT || strlen(src) > LITE_JS_SOURCE_LIMIT) {
        jstring rejected = (*env)->NewStringUTF(env, "");
        (*env)->ReleaseStringUTFChars(env,html,markup);
        (*env)->ReleaseStringUTFChars(env,source,src);
        return rejected;
    }
    Node*root=dom_parse(markup);created_node_count=0;int64_t deadline=0;JSRuntime*rt=lite_new_js_runtime(&deadline);JSContext*ctx=rt?JS_NewContext(rt):NULL;char*out=NULL;
    if(root&&rt&&ctx&&lite_js_bind_dom(ctx,root)){
        JSValue value=JS_Eval(ctx,src,strlen(src),"<page>",JS_EVAL_TYPE_GLOBAL);if(JS_IsException(value)){JSValue ex=JS_GetException(ctx);JS_FreeValue(ctx,ex);}JS_FreeValue(ctx,value);
        css_apply(root,width);layout_tree(root,width);Node*target=find_event_target(root,(int)x,(int)y);
        if(target){LiteEvent event={0};event.type=type;event.bubbles=1;event.cancelable=1;dom_dispatch_event(target,&event);}
        out=dom_serialize(root);
    }
    jstring result=(*env)->NewStringUTF(env,out?out:markup);free(out);if(ctx){free_js_listeners(ctx);JS_FreeContext(ctx);}if(rt)JS_FreeRuntime(rt);if(root)dom_free(root);
    (*env)->ReleaseStringUTFChars(env,html,markup);(*env)->ReleaseStringUTFChars(env,source,src);return result;
}
static jstring evaluate_html(JNIEnv*env,jstring html,jstring source){
    const char*markup=(*env)->GetStringUTFChars(env,html,NULL);const char*src=(*env)->GetStringUTFChars(env,source,NULL);if(!markup||!src){if(markup)(*env)->ReleaseStringUTFChars(env,html,markup);if(src)(*env)->ReleaseStringUTFChars(env,source,src);return (*env)->NewStringUTF(env,"");}
    if (strlen(markup) > LITE_HTML_INPUT_LIMIT || strlen(src) > LITE_JS_SOURCE_LIMIT) {
        jstring rejected = (*env)->NewStringUTF(env, "");
        (*env)->ReleaseStringUTFChars(env,html,markup);
        (*env)->ReleaseStringUTFChars(env,source,src);
        return rejected;
    }
    Node*root=dom_parse(markup);created_node_count=0;int64_t deadline=0;JSRuntime*rt=lite_new_js_runtime(&deadline);JSContext*ctx=rt?JS_NewContext(rt):NULL;char*out=NULL;
    if(root&&rt&&ctx&&lite_js_bind_dom(ctx,root)){JSValue v=JS_Eval(ctx,src,strlen(src),"<page>",JS_EVAL_TYPE_GLOBAL);if(JS_IsException(v)){JSValue ex=JS_GetException(ctx);JS_FreeValue(ctx,ex);}JS_FreeValue(ctx,v);LiteEvent ready={0};ready.type="DOMContentLoaded";ready.bubbles=1;dom_dispatch_event(root,&ready);LiteEvent load={0};load.type="load";load.bubbles=0;dom_dispatch_event(root,&load);out=dom_serialize(root);}
    jstring result=(*env)->NewStringUTF(env,out?out:markup);free(out);if(ctx){free_js_listeners(ctx);JS_FreeContext(ctx);}if(rt)JS_FreeRuntime(rt);if(root)dom_free(root);
    (*env)->ReleaseStringUTFChars(env,html,markup);(*env)->ReleaseStringUTFChars(env,source,src);return result;
}
#else
int lite_js_bind_dom(void *opaque_ctx,Node*root){(void)opaque_ctx;(void)root;return 0;}
#endif
JNIEXPORT jboolean JNICALL Java_id_litebrowser_MainActivity_nativeHasJavaScript(JNIEnv*env,jobject thiz){(void)env;(void)thiz;
#ifdef LITE_WITH_QUICKJS
return JNI_TRUE;
#else
return JNI_FALSE;
#endif
}
JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeEvaluateJavaScript(JNIEnv*env,jobject thiz,jstring source){(void)thiz;
#ifdef LITE_WITH_QUICKJS
jstring empty=(*env)->NewStringUTF(env,"<html><body></body></html>");jstring result=evaluate_html(env,empty,source);(*env)->DeleteLocalRef(env,empty);return result;
#else
(void)source;return (*env)->NewStringUTF(env,"JavaScript runtime is not bundled in this build.");
#endif
}
JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeEvaluateJavaScriptForHtml(JNIEnv*env,jobject thiz,jstring html,jstring source){(void)thiz;
#ifdef LITE_WITH_QUICKJS
return evaluate_html(env,html,source);
#else
(void)html;(void)source;return (*env)->NewStringUTF(env,"JavaScript runtime is not bundled in this build.");
#endif
}

JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeDispatchJavaScriptEventForHtml(JNIEnv*env,jobject thiz,jstring html,jstring source,jint width,jfloat x,jfloat y,jstring event_type){
    (void)thiz;
#ifdef LITE_WITH_QUICKJS
    if(!html||!source||!event_type||width<1||width>4096)return (*env)->NewStringUTF(env,"");
    const char*type=(*env)->GetStringUTFChars(env,event_type,NULL);if(!type)return (*env)->NewStringUTF(env,"");
    jstring result=dispatch_html_event(env,html,source,width,x,y,type);(*env)->ReleaseStringUTFChars(env,event_type,type);return result;
#else
    (void)html;(void)source;(void)width;(void)x;(void)y;(void)event_type;return (*env)->NewStringUTF(env,"");
#endif
}
