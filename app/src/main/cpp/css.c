#include "lite_engine.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdio.h>
#include <pthread.h>

typedef struct Rule { char *selector, *declarations; int specificity, order; struct Rule *next; } Rule;
static Rule *rules;
static int rule_order;
static pthread_mutex_t css_mutex = PTHREAD_MUTEX_INITIALIZER;

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e=s+strlen(s); while(e>s && isspace((unsigned char)e[-1])) *--e=0;
    return s;
}
static int cieq(const char*a,const char*b) {
    if(!a||!b)return 0;
    while(*a&&*b) if(tolower((unsigned char)*a++)!=tolower((unsigned char)*b++)) return 0;
    return *a==*b;
}
static char *dup_trim(const char *s,size_t n) {
    char *p=(char*)calloc(n+1,1); if(!p)return NULL; memcpy(p,s,n); return trim(p);
}
static int parse_length(const char *v,int fallback) {
    while(isspace((unsigned char)*v))v++;
    if(cieq(v,"auto")||cieq(v,"normal")||cieq(v,"inherit"))return fallback;
    char *end=NULL; long x=strtol(v,&end,10);
    if(end==v)return fallback;
    while(isspace((unsigned char)*end))end++;
    if(*end && strncasecmp(end,"px",2)!=0 && *end!=';') return fallback;
    if(x>32767)x=32767; if(x< -32768)x=-32768;
    return (int)x;
}
static uint32_t parse_color(const char *v,uint32_t old) {
    if(!v)return old;
    if(cieq(v,"transparent"))return 0;
    if(cieq(v,"black"))return 0xff000000u;
    if(cieq(v,"white"))return 0xffffffffu;
    if(cieq(v,"red"))return 0xffff0000u;
    if(cieq(v,"blue"))return 0xff0000ffu;
    if(cieq(v,"green"))return 0xff008000u;
    if(cieq(v,"gray")||cieq(v,"grey"))return 0xff808080u;
    if(cieq(v,"yellow"))return 0xffffff00u;
    if(cieq(v,"navy"))return 0xff000080u;
    if(cieq(v,"purple"))return 0xff800080u;
    if(cieq(v,"silver"))return 0xffc0c0c0u;
    if(*v=='#') {
        unsigned long n=strtoul(v+1,NULL,16); size_t l=strlen(v+1);
        if(l==6)return 0xff000000u|(uint32_t)n;
        if(l==3){int r=(n>>8)&15,g=(n>>4)&15,b=n&15;return 0xff000000u|(r*17u<<16)|(g*17u<<8)|(b*17u);}
    }
    return old;
}
static void set_box(int *all,int *top,int *right,int *bottom,int *left,const char *v) {
    char buf[128]; snprintf(buf,sizeof(buf),"%s",v);
    char *tok[4]={0}; int n=0; char *save=NULL;
    for(char *p=strtok_r(buf," \t\r\n",&save);p&&n<4;p=strtok_r(NULL," \t\r\n",&save))tok[n++]=p;
    if(!n)return;
    int a=parse_length(tok[0],0),b=n>1?parse_length(tok[1],a):a;
    int c=n>2?parse_length(tok[2],a):a,d=n>3?parse_length(tok[3],b):b;
    *all=a;*top=a;*right=b;*bottom=c;*left=d;
}
static void declaration(Node*n,char*k,char*v) {
    k=trim(k);v=trim(v);
    if(cieq(k,"display")) {
        if(cieq(v,"none")){n->display_none=1;n->display=LITE_DISPLAY_NONE;}
        else if(cieq(v,"block")){n->display_none=0;n->display=LITE_DISPLAY_BLOCK;}
        else if(cieq(v,"inline-block")){n->display_none=0;n->display=LITE_DISPLAY_INLINE_BLOCK;}
        else if(cieq(v,"inline")){n->display_none=0;n->display=LITE_DISPLAY_INLINE;}
    } else if(cieq(k,"color")) n->color=parse_color(v,n->color);
    else if(cieq(k,"background-color")||cieq(k,"background")) n->background=parse_color(v,n->background);
    else if(cieq(k,"border-color")) n->border_color=parse_color(v,n->border_color);
    else if(cieq(k,"border")||cieq(k,"border-width")) {
        char *p=v; while(*p&&!isdigit((unsigned char)*p))p++;
        n->border_width=parse_length(p,n->border_width);
        if(strstr(v,"red"))n->border_color=0xffff0000u;
        else if(strstr(v,"blue"))n->border_color=0xff0000ffu;
        else if(strstr(v,"black"))n->border_color=0xff000000u;
    } else if(cieq(k,"font-size")) n->font_size=parse_length(v,n->font_size);
    else if(cieq(k,"font-weight")) n->font_weight=(cieq(v,"bold")||atoi(v)>=600)?700:400;
    else if(cieq(k,"text-align")) n->text_align=cieq(v,"center")?1:cieq(v,"right")?2:cieq(v,"justify")?3:0;
    else if(cieq(k,"margin")) set_box(&n->margin,&n->margin_top,&n->margin_right,&n->margin_bottom,&n->margin_left,v);
    else if(cieq(k,"padding")) set_box(&n->padding,&n->padding_top,&n->padding_right,&n->padding_bottom,&n->padding_left,v);
    else if(cieq(k,"margin-top"))n->margin_top=parse_length(v,n->margin_top);
    else if(cieq(k,"margin-right"))n->margin_right=parse_length(v,n->margin_right);
    else if(cieq(k,"margin-bottom"))n->margin_bottom=parse_length(v,n->margin_bottom);
    else if(cieq(k,"margin-left"))n->margin_left=parse_length(v,n->margin_left);
    else if(cieq(k,"padding-top"))n->padding_top=parse_length(v,n->padding_top);
    else if(cieq(k,"padding-right"))n->padding_right=parse_length(v,n->padding_right);
    else if(cieq(k,"padding-bottom"))n->padding_bottom=parse_length(v,n->padding_bottom);
    else if(cieq(k,"padding-left"))n->padding_left=parse_length(v,n->padding_left);
    else if(cieq(k,"width"))n->width=parse_length(v,n->width);
    else if(cieq(k,"height"))n->height=parse_length(v,n->height);
    else if(cieq(k,"min-width"))n->min_width=parse_length(v,n->min_width);
    else if(cieq(k,"max-width"))n->max_width=parse_length(v,n->max_width);
    else if(cieq(k,"float"))n->float_mode=cieq(v,"left")?LITE_FLOAT_LEFT:cieq(v,"right")?LITE_FLOAT_RIGHT:LITE_FLOAT_NONE;
    else if(cieq(k,"position"))n->position=cieq(v,"relative")?LITE_POSITION_RELATIVE:cieq(v,"absolute")?LITE_POSITION_ABSOLUTE:cieq(v,"fixed")?LITE_POSITION_FIXED:LITE_POSITION_STATIC;
}
static void apply_declarations(Node*n,const char*src) {
    char *buf=strdup(src?src:""); if(!buf)return;
    char *save=NULL;
    for(char *d=strtok_r(buf,";",&save);d;d=strtok_r(NULL,";",&save)) {
        char *colon=strchr(d,':');if(!colon)continue;*colon++=0;
        declaration(n,d,colon);
    }
    free(buf);
}
static int class_has(const char *classes,const char *name) {
    if(!classes||!name)return 0;size_t n=strlen(name);const char*p=classes;
    while(*p){while(isspace((unsigned char)*p))p++;const char*q=p;while(*q&&!isspace((unsigned char)*q))q++;
        if((size_t)(q-p)==n&&!strncasecmp(p,name,n))return 1;p=q;
    }return 0;
}
static int simple_match(Node*n,const char*s,size_t len,int *spec) {
    if(!n||!s||!len)return 0;
    char *q=dup_trim(s,len);if(!q)return 0;
    int ok=1;char *p=q;
    if(*p=='*'){p++;}
    else if(*p=='#'){p++;char *e=p;while(*e&&*e!='.'&&*e!='#')e++;char save=*e;*e=0;ok=n->id&&cieq(n->id,p);*e=save;*spec+=100;p=e;}
    else if(*p=='.'){p++;char *e=p;while(*e&&*e!='.'&&*e!='#')e++;char save=*e;*e=0;ok=class_has(n->cls,p);*e=save;*spec+=10;p=e;}
    else {char *e=p;while(*e&&*e!='.'&&*e!='#')e++;char save=*e;*e=0;ok=cieq(n->tag,p);*e=save;if(*p!='*')*spec+=1;p=e;}
    while(ok&&*p){if(*p=='.'||*p=='#'){char kind=*p++;char *e=p;while(*e&&*e!='.'&&*e!='#')e++;char save=*e;*e=0;
            if(kind=='.'){ok=class_has(n->cls,p);*spec+=10;}else{ok=n->id&&cieq(n->id,p);*spec+=100;}*e=save;p=e;
        }else {ok=0;}}
    free(q);return ok;
}
static int selector_match(Node*n,const char*selector,int *specificity) {
    char *buf=strdup(selector);if(!buf)return 0;
    char *parts[24];int count=0;char *p=buf;
    while(*p&&count<24){while(isspace((unsigned char)*p))p++;if(!*p)break;parts[count++]=p;while(*p&&!isspace((unsigned char)*p))p++;if(*p)*p++=0;}
    Node *cur=n;int spec=0,ok=1;
    for(int i=count-1;i>=0&&ok;i--){int local=0;if(!simple_match(cur,parts[i],strlen(parts[i]),&local)){Node *a=cur?cur->parent:NULL;while(a&&!simple_match(a,parts[i],strlen(parts[i]),&local))a=a->parent;if(!a){ok=0;break;}cur=a;}else if(i>0)cur=cur->parent;spec+=local;}
    free(buf);if(ok)*specificity=spec;return ok;
}
static void add_rule(const char*sel,const char*decl) {
    Rule*r=(Rule*)calloc(1,sizeof(Rule));if(!r)return;r->selector=strdup(sel);r->declarations=strdup(decl);r->order=rule_order++;
    int spec=0;char *tmp=strdup(sel),*save=NULL;for(char*p=strtok_r(tmp," ",&save);p;p=strtok_r(NULL," ",&save)){int z=0;simple_match(NULL,p,strlen(p),&z);if(strchr(p,'#'))z+=100;if(strchr(p,'.'))z+=10;if(isalpha((unsigned char)*p))z+=1;spec+=z;}free(tmp);r->specificity=spec;
    if(!rules)rules=r;else{Rule*t=rules;while(t->next)t=t->next;t->next=r;}
}
static void parse_stylesheet(const char*css) {
    if(!css)return;const char*p=css;
    while(*p){while(isspace((unsigned char)*p))p++;if(!*p)break;
        if(!strncmp(p,"/*",2)){const char*e=strstr(p+2,"*/");p=e?e+2:p+strlen(p);continue;}
        const char*o=strchr(p,'{');if(!o)break;const char*c=strchr(o+1,'}');if(!c)break;
        char *sels=dup_trim(p,(size_t)(o-p));char *decl=dup_trim(o+1,(size_t)(c-o-1));
        char *save=NULL;for(char*s=strtok_r(sels,",",&save);s;s=strtok_r(NULL,",",&save))add_rule(trim(s),decl);
        free(sels);free(decl);p=c+1;
    }
}
static void collect_styles(Node*n) {
    for(Node*c=n->first;c;c=c->next){
        if(cieq(c->tag,"style")){size_t len=0;for(Node*t=c->first;t;t=t->next)if(t->text)len+=strlen(t->text);
            char*b=(char*)calloc(len+1,1);size_t at=0;for(Node*t=c->first;t;t=t->next)if(t->text){size_t z=strlen(t->text);memcpy(b+at,t->text,z);at+=z;}parse_stylesheet(b);free(b);}
        collect_styles(c);
    }
}
static void apply_rules(Node*n) {
    for(Node*c=n->first;c;c=c->next){
        c->color=n->color;
        c->font_size=n->font_size;
        c->font_weight=n->font_weight;
        int best[64]={0};(void)best;
        for(int pass=0;pass<3;pass++)for(Rule*r=rules;r;r=r->next){int spec=0;if(selector_match(c,r->selector,&spec)&&((pass==0&&spec<10)||(pass==1&&spec>=10&&spec<100)||(pass==2&&spec>=100)))apply_declarations(c,r->declarations);}
        if(c->style)apply_declarations(c,c->style);
        if(cieq(c->tag,"head")||cieq(c->tag,"script")||cieq(c->tag,"style")||cieq(c->tag,"meta")||cieq(c->tag,"title")||cieq(c->tag,"link")){c->display_none=1;c->display=LITE_DISPLAY_NONE;}
        if(cieq(c->tag,"html")||cieq(c->tag,"body")||cieq(c->tag,"div")||cieq(c->tag,"p")||cieq(c->tag,"h1")||cieq(c->tag,"h2")||cieq(c->tag,"h3")||cieq(c->tag,"h4")||cieq(c->tag,"h5")||cieq(c->tag,"h6")||cieq(c->tag,"section")||cieq(c->tag,"article")||cieq(c->tag,"header")||cieq(c->tag,"footer")||cieq(c->tag,"main")||cieq(c->tag,"ul")||cieq(c->tag,"ol")||cieq(c->tag,"li")||cieq(c->tag,"blockquote")||cieq(c->tag,"pre")||cieq(c->tag,"form"))if(c->display==LITE_DISPLAY_INLINE)c->display=LITE_DISPLAY_BLOCK;
        if(cieq(c->tag,"h1")){if(c->font_size==16)c->font_size=32;c->font_weight=700;}
        else if(cieq(c->tag,"h2")){if(c->font_size==16)c->font_size=24;c->font_weight=700;}
        else if(cieq(c->tag,"h3")){if(c->font_size==16)c->font_size=19;c->font_weight=700;}
        else if(cieq(c->tag,"b")||cieq(c->tag,"strong"))c->font_weight=700;
        if(c->font_size<8)c->font_size=8;if(c->font_size>72)c->font_size=72;
        apply_rules(c);
    }
}
void css_apply(Node*root) {
    pthread_mutex_lock(&css_mutex);
    while(rules){Rule*n=rules->next;free(rules->selector);free(rules->declarations);free(rules);rules=n;}
    rule_order=0;collect_styles(root);apply_rules(root);
    while(rules){Rule*n=rules->next;free(rules->selector);free(rules->declarations);free(rules);rules=n;}
    pthread_mutex_unlock(&css_mutex);
}
