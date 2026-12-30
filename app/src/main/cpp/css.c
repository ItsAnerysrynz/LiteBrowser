#include "lite_engine.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdio.h>
#include <pthread.h>

typedef struct Rule { char *selector, *declarations; int specificity, order; struct Rule *next; } Rule;
typedef struct PseudoRule { char *selector, *declarations; int after; struct PseudoRule *next; } PseudoRule;
static Rule *rules;
static PseudoRule *pseudo_rules;
static int rule_order;
static int active_viewport_width = 360;
static pthread_mutex_t css_mutex = PTHREAD_MUTEX_INITIALIZER;
static int important_pass = 0;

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
    char *p=(char*)calloc(n+1,1); if(!p)return NULL; memcpy(p,s,n);
    char *t=trim(p); if(t!=p) memmove(p,t,strlen(t)+1);
    return p;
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

static int parse_percent(const char *v) {
    char *e=NULL; double d=strtod(v,&e);
    while(e && isspace((unsigned char)*e))e++;
    return (e && *e=='%') ? (int)d : -1;
}

static uint32_t parse_color(const char *v,uint32_t old);
static uint32_t parse_gradient_color(const char *v, uint32_t fallback) {
    while (*v && isspace((unsigned char)*v)) v++;
    return parse_color(v, fallback);
}
static void parse_gradient(Node *n, const char *v) {
    const char *g = strstr(v, "linear-gradient(");
    if (!g) return;
    g += 15;
    const char *end = strrchr(g, ')');
    if (!end) return;
    char buf[256]; size_t len=(size_t)(end-g); if(len>=sizeof(buf))len=sizeof(buf)-1;
    memcpy(buf,g,len); buf[len]=0;
    char *comma=strchr(buf, ',');
    if(!comma) return;
    *comma++=0;
    n->gradient_angle=180;
    if(strstr(buf,"90deg")) n->gradient_angle=90;
    else if(strstr(buf,"0deg")) n->gradient_angle=0;
    char *second=strchr(comma, ','); if(second)*second=0;
    n->gradient_start=parse_gradient_color(comma,0xffeeeeeeu);
    if(second) n->gradient_end=parse_gradient_color(second+1,0xff333333u);
    else n->gradient_end=parse_gradient_color(comma,0xff333333u);
    n->has_gradient=1;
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
    if(k[0]=='-'&&k[1]=='-') {
        size_t old=n->custom_properties?strlen(n->custom_properties):0, add=strlen(k)+strlen(v)+2;
        char *buf=(char*)realloc(n->custom_properties,old+add+1);
        if(buf){n->custom_properties=buf;snprintf(buf+old,add+1,"%s:%s;",k,v);}
        return;
    }
    if(cieq(k,"display")) {
        if(cieq(v,"none")){n->display_none=1;n->display=LITE_DISPLAY_NONE;}
        else if(cieq(v,"flex")||cieq(v,"inline-flex")){n->display_none=0;n->display=LITE_DISPLAY_FLEX;}
        else if(cieq(v,"grid")||cieq(v,"inline-grid")){n->display_none=0;n->display=LITE_DISPLAY_GRID;}
        else if(cieq(v,"block")){n->display_none=0;n->display=LITE_DISPLAY_BLOCK;}
        else if(cieq(v,"inline-block")){n->display_none=0;n->display=LITE_DISPLAY_INLINE_BLOCK;}
        else if(cieq(v,"inline")){n->display_none=0;n->display=LITE_DISPLAY_INLINE;}
    } else if(cieq(k,"color")) n->color=parse_color(v,n->color);
    else if(cieq(k,"background-color")) n->background=parse_color(v,n->background);
    else if(cieq(k,"background")) {
        if(strstr(v,"linear-gradient(")) parse_gradient(n,v);
        else n->background=parse_color(v,n->background);
    }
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
    else if(cieq(k,"height"))n->height=parse_length(v,n->height);
    else if(cieq(k,"min-height"))n->min_height=parse_length(v,n->min_height);
    else if(cieq(k,"max-height"))n->max_height=parse_length(v,n->max_height);
    else if(cieq(k,"overflow"))n->overflow=cieq(v,"hidden")||cieq(v,"clip")?1:cieq(v,"scroll")?2:cieq(v,"auto")?3:0;
    else if(cieq(k,"float"))n->float_mode=cieq(v,"left")?LITE_FLOAT_LEFT:cieq(v,"right")?LITE_FLOAT_RIGHT:LITE_FLOAT_NONE;
    else if(cieq(k,"gap")){n->gap=parse_length(v,n->gap);n->row_gap=n->column_gap=n->gap;}
    else if(cieq(k,"row-gap"))n->row_gap=parse_length(v,n->row_gap);
    else if(cieq(k,"column-gap"))n->column_gap=parse_length(v,n->column_gap);
    else if(cieq(k,"flex-direction"))n->flex_direction=cieq(v,"column")||cieq(v,"column-reverse")?1:0;
    else if(cieq(k,"flex-grow"))n->flex_grow=atoi(v)<0?0:atoi(v);
    else if(cieq(k,"flex-shrink"))n->flex_shrink=atoi(v)<0?0:atoi(v);
    else if(cieq(k,"flex-basis")){int pc=parse_percent(v);n->flex_basis=pc>=0?-2:parse_length(v,-1);if(pc>=0)n->width_percent=pc;}
    else if(cieq(k,"flex")){char fb[96];snprintf(fb,sizeof(fb),"%s",v);char *save=NULL,*tok=strtok_r(fb," \t",&save);int vals[3]={0,1,-1},i=0;while(tok&&i<3){if(strchr(tok,'p')||strchr(tok,'%'))vals[2]=parse_length(tok,-1);else vals[i]=atoi(tok);tok=strtok_r(NULL," \t",&save);i++;}n->flex_grow=vals[0]<0?0:vals[0];n->flex_shrink=vals[1]<0?0:vals[1];n->flex_basis=vals[2];}
    else if(cieq(k,"flex-wrap"))n->flex_wrap=cieq(v,"wrap")||cieq(v,"wrap-reverse");
    else if(cieq(k,"justify-content"))n->justify_content=cieq(v,"center")?1:cieq(v,"flex-end")||cieq(v,"end")?2:cieq(v,"space-between")?3:cieq(v,"space-around")?4:cieq(v,"space-evenly")?5:0;
    else if(cieq(k,"align-items"))n->align_items=cieq(v,"center")?1:cieq(v,"flex-end")?2:cieq(v,"stretch")?3:0;
    else if(cieq(k,"align-self"))n->align_self=cieq(v,"center")?1:cieq(v,"flex-end")?2:cieq(v,"stretch")?3:0;
    else if(cieq(k,"grid-template-columns")){
        n->grid_cols=0;char b[256];snprintf(b,sizeof(b),"%s",v);char *save=NULL;
        for(char*t=strtok_r(b," \t",&save);t&&n->grid_cols<12;t=strtok_r(NULL," \t",&save)){
            int i=n->grid_cols++;n->grid_tracks[i]=parse_length(t,0);n->grid_fr[i]=strstr(t,"fr")? (atoi(t)>0?atoi(t):1):0;
        }
        if(strstr(v,"repeat(")){int count=0;const char*q=strstr(v,"repeat(")+7;count=atoi(q);if(count>0&&count<=12){const char*comma=strchr(q,',');if(comma){const char*e=strchr(comma,')');if(e){char track[32]={0};size_t l=(size_t)(e-comma-1);if(l>31)l=31;memcpy(track,comma+1,l);int val=parse_length(track,0),fr=strstr(track,"fr")?1:0;n->grid_cols=count;for(int i=0;i<count;i++){n->grid_tracks[i]=val;n->grid_fr[i]=fr;}}}}}
    }
    else if(cieq(k,"width")){int pc=parse_percent(v);if(pc>=0)n->width_percent=pc;else n->width=parse_length(v,n->width);}
    else if(cieq(k,"min-width")){int pc=parse_percent(v);if(pc>=0)n->min_width_percent=pc;else n->min_width=parse_length(v,n->min_width);}
    else if(cieq(k,"max-width")){int pc=parse_percent(v);if(pc>=0)n->max_width_percent=pc;else n->max_width=parse_length(v,n->max_width);}
    else if(cieq(k,"box-sizing"))n->box_sizing=cieq(v,"border-box");
    else if(cieq(k,"position"))n->position=cieq(v,"relative")?LITE_POSITION_RELATIVE:cieq(v,"absolute")?LITE_POSITION_ABSOLUTE:cieq(v,"fixed")?LITE_POSITION_FIXED:LITE_POSITION_STATIC;
    else if(cieq(k,"transform")) {
        const char *p;
        if((p=strstr(v,"translate("))!=NULL) {
            p+=10; n->translate_x=parse_length(p,0);
            const char *comma=strchr(p,','); if(comma)n->translate_y=parse_length(comma+1,0);
        }
        if((p=strstr(v,"translateX("))!=NULL)n->translate_x=parse_length(p+10,0);
        if((p=strstr(v,"translateY("))!=NULL)n->translate_y=parse_length(p+10,0);
        if((p=strstr(v,"scale("))!=NULL) {
            double a=strtod(p+6,NULL); if(a>0.05&&a<8)n->scale_x=(int)(a*100);
            const char *comma=strchr(p,','); double b=comma?strtod(comma+1,NULL):a;
            if(b>0.05&&b<8)n->scale_y=(int)(b*100);
        }
    }
    else if(cieq(k,"grid-auto-flow")) n->grid_auto_flow=strstr(v,"column")?1:0;
    else if(cieq(k,"grid-auto-columns")) {n->grid_auto_cols=parse_length(v,0); if(n->grid_auto_cols<0)n->grid_auto_cols=0;}
    else if(cieq(k,"grid-auto-rows")) {n->grid_auto_rows=parse_length(v,0); if(n->grid_auto_rows<0)n->grid_auto_rows=0;}
}
static const char *custom_lookup(Node *n,const char *name) {
    for(Node *cur=n;cur;cur=cur->parent) {
        const char *p=cur->custom_properties;
        while(p&&*p) {
            while(*p==';'||isspace((unsigned char)*p))p++;
            const char *colon=strchr(p,':');if(!colon)break;
            const char *end=strchr(colon+1,';');if(!end)end=p+strlen(p);
            size_t nl=(size_t)(colon-p);
            if(strlen(name)==nl&&!strncmp(p,name,nl)) {
                static char value[512];size_t l=(size_t)(end-colon-1);if(l>=sizeof(value))l=sizeof(value)-1;
                memcpy(value,colon+1,l);value[l]=0;return value;
            }
            p=*end?end+1:end;
        }
    }
    return NULL;
}
static char *resolve_var_value(Node*n,const char*v) {
    const char *start=strstr(v,"var(");if(!start)return strdup(v);
    const char *close=strchr(start,')');if(!close)return strdup(v);
    const char *arg=start+4;while(isspace((unsigned char)*arg))arg++;
    const char *comma=memchr(arg,',',(size_t)(close-arg));
    const char *name_end=comma?comma:close;
    while(name_end>arg&&isspace((unsigned char)name_end[-1]))name_end--;
    char name[128];size_t nl=(size_t)(name_end-arg);if(nl>=sizeof(name))nl=sizeof(name)-1;
    memcpy(name,arg,nl);name[nl]=0;
    const char *replacement=custom_lookup(n,name);
    char fallback[256]={0};
    if(!replacement&&comma){size_t fl=(size_t)(close-comma-1);if(fl>=sizeof(fallback))fl=sizeof(fallback)-1;memcpy(fallback,comma+1,fl);replacement=trim(fallback);}
    if(!replacement)return strdup(v);
    size_t prefix=(size_t)(start-v), suffix=strlen(close+1), rl=strlen(replacement);
    char *out=(char*)calloc(prefix+rl+suffix+1,1);if(!out)return strdup(v);
    memcpy(out,v,prefix);memcpy(out+prefix,replacement,rl);memcpy(out+prefix+rl,close+1,suffix);return out;
}
static void apply_declarations(Node*n,const char*src) {
    char *buf=strdup(src?src:""); if(!buf)return;
    /* CSS custom properties are collected first so declaration order is irrelevant. */
    char *passbuf=strdup(buf), *save=NULL;
    if(passbuf) {
        for(char *d=strtok_r(passbuf,";",&save);d;d=strtok_r(NULL,";",&save)) {
            char *colon=strchr(d,':');if(!colon)continue;*colon++=0;
            char *key=trim(d);if(key[0]=='-'&&key[1]=='-')declaration(n,key,trim(colon));
        }
        free(passbuf);
    }
    save=NULL;
    for(char *d=strtok_r(buf,";",&save);d;d=strtok_r(NULL,";",&save)) {
        char *colon=strchr(d,':');if(!colon)continue;*colon++=0;
        char *key=trim(d);if(key[0]=='-'&&key[1]=='-')continue;
        char *value=trim(colon);char *imp=strstr(value,"!important");int is_important=imp!=NULL;
        if(is_important){*imp=0;value=trim(value);}
        if(is_important!=important_pass)continue;
        char *resolved=resolve_var_value(n,value);
        declaration(n,key,resolved?resolved:value);
        free(resolved);
    }
    free(buf);
}
static int class_has(const char *classes,const char *name) {
    if(!classes||!name)return 0;size_t n=strlen(name);const char*p=classes;
    while(*p){while(isspace((unsigned char)*p))p++;const char*q=p;while(*q&&!isspace((unsigned char)*q))q++;
        if((size_t)(q-p)==n&&!strncasecmp(p,name,n))return 1;p=q;
    }return 0;
}
static int element_index(const Node *n) {
    if (!n || !n->parent) return 0;
    int i=0; for (const Node *c=n->parent->first;c;c=c->next)
        if (c->tag && c->tag[0]!='#') { i++; if(c==n)return i; }
    return 0;
}
static int simple_match(Node*n,const char*s,size_t len,int *spec) {
    if(!n||!n->tag||n->tag[0]=='#'||!s||!len)return 0;
    char *q=dup_trim(s,len); if(!q)return 0;
    int ok=1; char *p=q;
    if(*p=='*')p++;
    else if(isalpha((unsigned char)*p)) { char *e=p;while(*e&&(isalnum((unsigned char)*e)||*e=='-'||*e=='_'))e++;char z=*e;*e=0;ok=cieq(n->tag,p);*e=z;p=e;*spec+=1; }
    while(ok&&*p) {
        if(*p=='#'||*p=='.') { char kind=*p++;char *e=p;while(*e&&(isalnum((unsigned char)*e)||*e=='-'||*e=='_'))e++;if(e==p){ok=0;break;}char z=*e;*e=0;ok=kind=='#'?(n->id&&cieq(n->id,p)):class_has(n->cls,p);*e=z;*spec+=kind=='#'?100:10;p=e; }
        else if(*p=='[') { char *e=strchr(p,']');if(!e){ok=0;break;}char z=*e;*e=0;char *a=p+1;while(isspace((unsigned char)*a))a++;char *eq=strchr(a,'=');if(eq)*eq++=0;char *name=trim(a);const char *v=dom_get_attribute(n,name);if(!eq)ok=v!=NULL;else {while(isspace((unsigned char)*eq))eq++;size_t vl=strlen(eq);while(vl&&isspace((unsigned char)eq[vl-1]))eq[--vl]=0;if(vl>=2&&((*eq=='\''&&eq[vl-1]=='\'')||(*eq=='"'&&eq[vl-1]=='"'))){eq[vl-1]=0;eq++;}ok=v&&strcmp(v,eq)==0;}*e=z;*spec+=10;p=e+1; }
        else if(*p==':') { p++;int pseudo_element=0;if(*p==':'){pseudo_element=1;p++;}char *e=p;while(*e&&(isalnum((unsigned char)*e)||*e=='-'))e++;char z=*e;*e=0;char name[64];snprintf(name,sizeof(name),"%s",p);*e=z;p=e;char *arg=NULL;if(*p=='('){char *close=strchr(p,')');if(!close){ok=0;break;}*close=0;arg=p+1;p=close+1;}
            int idx=element_index(n),total=0;for(Node*c=n->parent?n->parent->first:NULL;c;c=c->next)if(c->tag&&c->tag[0]!='#')total++;
            if(pseudo_element){*spec+=1;ok=0;}
            else { *spec+=10;
                if(!strcmp(name,"first-child"))ok=idx==1;
                else if(!strcmp(name,"last-child"))ok=idx>0&&idx==total;
                else if(!strcmp(name,"only-child"))ok=idx==1&&total==1;
                else if(!strcmp(name,"root"))ok=n->parent&&cieq(n->parent->tag,"document");
                else if(!strcmp(name,"nth-child")&&arg){char *a=trim(arg);if(!strcmp(a,"odd"))ok=idx%2==1;else if(!strcmp(a,"even"))ok=idx>0&&idx%2==0;else ok=idx==atoi(a);}
                else if(!strcmp(name,"not")&&arg){int sub=0;ok=!simple_match(n,arg,strlen(arg),&sub);*spec+=sub-10;}
                else ok=0;
            }
        } else {ok=0;}
    }
    free(q);return ok;
}
static int match_selector_parts(Node *node,char **parts,char *comb,int index,int *specificity) {
    if(!node||index<0)return 0;
    int local=0;if(!simple_match(node,parts[index],strlen(parts[index]),&local))return 0;
    if(index==0){*specificity+=local;return 1;}
    char relation=comb[index-1];
    if(relation=='>') {
        int child_spec=0;if(match_selector_parts(node->parent,parts,comb,index-1,&child_spec)){*specificity+=local+child_spec;return 1;}return 0;
    }
    if(relation=='+') {
        Node *previous=NULL;for(Node*c=node->parent?node->parent->first:NULL;c&&c!=node;c=c->next)if(c->tag&&c->tag[0]!='#')previous=c;
        int sibling_spec=0;if(match_selector_parts(previous,parts,comb,index-1,&sibling_spec)){*specificity+=local+sibling_spec;return 1;}return 0;
    }
    for(Node *ancestor=node->parent;ancestor;ancestor=ancestor->parent) {
        int ancestor_spec=0;if(match_selector_parts(ancestor,parts,comb,index-1,&ancestor_spec)){*specificity+=local+ancestor_spec;return 1;}
    }
    return 0;
}
static int selector_match(Node*n,const char*selector,int *specificity) {
    if(!n||!selector)return 0;
    char *buf=strdup(selector);if(!buf)return 0;
    char *parts[32];char comb[32]={0};int count=0;char *start=buf;int bracket=0,paren=0;
    for(char *p=buf;;p++) {
        char c=*p;
        if(c=='[')bracket++;else if(c==']'&&bracket)bracket--;
        else if(c=='(')paren++;else if(c==')'&&paren)paren--;
        if(c==0 || (!bracket&&!paren&&(isspace((unsigned char)c)||c=='>'||c=='+'))) {
            if(p>start && count<31) { *p=0;parts[count++]=start;start=p+1; }
            if(count>0 && (c=='>'||c=='+')) comb[count-1]=c;
            else if(count>0 && isspace((unsigned char)c) && comb[count-1]==0) comb[count-1]=' ';
            if(c==0)break;
            start=p+1;
        }
    }
    int total=0,ok=count>0&&match_selector_parts(n,parts,comb,count-1,&total);
    free(buf);if(ok&&specificity)*specificity=total;return ok;
}
int css_matches_selector(Node *node,const char *selector) { int specificity=0;return selector_match(node,selector,&specificity); }
static void add_rule(const char*sel,const char*decl) {
    Rule*r=(Rule*)calloc(1,sizeof(Rule));if(!r)return;r->selector=strdup(sel);r->declarations=strdup(decl);r->order=rule_order++;
    int spec=0; Node dummy={0}; dummy.tag="__specificity_probe__"; (void)selector_match(&dummy,sel,&spec); r->specificity=spec;
    if(!rules)rules=r;else{Rule*t=rules;while(t->next)t=t->next;t->next=r;}
}
static void add_pseudo_rule(const char *selector,const char *decl,int after) {
    PseudoRule *p=(PseudoRule*)calloc(1,sizeof(PseudoRule)); if(!p)return;
    p->selector=strdup(selector);p->declarations=strdup(decl);p->after=after;
    if(!pseudo_rules)pseudo_rules=p;else{PseudoRule*t=pseudo_rules;while(t->next)t=t->next;t->next=p;}
}
static void free_pseudo_rules(void) {
    while(pseudo_rules){PseudoRule*n=pseudo_rules->next;free(pseudo_rules->selector);free(pseudo_rules->declarations);free(pseudo_rules);pseudo_rules=n;}
}
static char *pseudo_content(const char *decl) {
    const char *p=strstr(decl,"content");if(!p)return NULL;p=strchr(p,':');if(!p)return NULL;p++;
    while(isspace((unsigned char)*p))p++;
    if(*p!='\''&&*p!='"')return NULL;
    char q=*p++;const char*e=strchr(p,q);if(!e)return NULL;
    return dup_trim(p,(size_t)(e-p));
}
static void apply_pseudo_nodes(Node *n) {
    if(!n || (n->tag && !strcmp(n->tag,"#text"))) return;
    for(PseudoRule *r=pseudo_rules;r;r=r->next) {
        int spec=0;
        if(selector_match(n,r->selector,&spec)) {
            char *content=pseudo_content(r->declarations);
            if(content) {
                Node *t=(Node*)calloc(1,sizeof(Node));if(!t){free(content);continue;}
                t->tag=strdup("#text");t->text=content;t->font_size=n->font_size;t->color=n->color;
                t->scale_x=t->scale_y=100;
                apply_declarations(t,r->declarations);
                if(r->after){t->parent=n;if(n->last)n->last->next=t;else n->first=t;n->last=t;}
                else {t->parent=n;t->next=n->first;n->first=t;if(!n->last)n->last=t;}
            }
        }
    }
    for(Node*c=n->first;c;c=c->next)apply_pseudo_nodes(c);
}
static void parse_stylesheet(const char*css) {
    if(!css)return;const char*p=css;
    while(*p){while(isspace((unsigned char)*p))p++;if(!*p)break;
        if(!strncmp(p,"/*",2)){const char*e=strstr(p+2,"*/");p=e?e+2:p+strlen(p);continue;}
        if(!strncmp(p,"@media",6)){
            const char *o=strchr(p,'{');if(!o)break;int depth=1;const char *e=o+1;
            while(*e&&depth){if(*e=='{')depth++;else if(*e=='}')depth--;e++;}
            char *cond=dup_trim(p+6,(size_t)(o-(p+6)));int minw=-1,maxw=-1;
            char *q=strstr(cond,"min-width");if(q){q=strchr(q,':');if(q)minw=parse_length(q+1,-1);}
            q=strstr(cond,"max-width");if(q){q=strchr(q,':');if(q)maxw=parse_length(q+1,-1);}
            if((minw<0||active_viewport_width>=minw)&&(maxw<0||active_viewport_width<=maxw)){
                char *inner=dup_trim(o+1,(size_t)((e-1)-(o+1)));parse_stylesheet(inner);free(inner);
            }
            free(cond);p=e;continue;
        }
        const char*o=strchr(p,'{');if(!o)break;const char*c=strchr(o+1,'}');if(!c)break;
        char *sels=dup_trim(p,(size_t)(o-p));char *decl=dup_trim(o+1,(size_t)(c-o-1));
        char *save=NULL;for(char*s=strtok_r(sels,",",&save);s;s=strtok_r(NULL,",",&save)){
            s=trim(s);char *before=strstr(s,"::before"),*after=strstr(s,"::after");
            if(before||after){char *mark=before?before:after;*mark=0;add_pseudo_rule(trim(s),decl,after!=NULL);}
            else add_rule(s,decl);
        }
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
typedef struct { Rule *rule; int specificity; } MatchedRule;
static int matched_compare(const void *a,const void *b) {
    const MatchedRule *x=a,*y=b;
    if(x->specificity!=y->specificity)return x->specificity<y->specificity?-1:1;
    return x->rule->order<y->rule->order?-1:x->rule->order>y->rule->order?1:0;
}
static void apply_rules(Node*n) {
    for(Node*c=n->first;c;c=c->next){
        c->color=n->color;c->font_size=n->font_size;c->font_weight=n->font_weight;
        size_t capacity=16,count=0;MatchedRule *matched=calloc(capacity,sizeof(*matched));
        for(Rule*r=rules;r;r=r->next){int spec=0;if(selector_match(c,r->selector,&spec)){
            if(count==capacity){capacity*=2;MatchedRule *next=realloc(matched,capacity*sizeof(*matched));if(!next)break;matched=next;}
            matched[count++]=(MatchedRule){r,spec};
        }}
        if(matched)qsort(matched,count,sizeof(*matched),matched_compare);
        for(int important=0;important<=1;important++){
            important_pass=important;
            for(size_t i=0;i<count;i++)apply_declarations(c,matched[i].rule->declarations);
            if(c->style)apply_declarations(c,c->style);
        }
        free(matched);important_pass=0;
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
void css_apply(Node*root, int viewport_width) {
    pthread_mutex_lock(&css_mutex);
    while(rules){Rule*n=rules->next;free(rules->selector);free(rules->declarations);free(rules);rules=n;}
    rule_order=0;free_pseudo_rules();active_viewport_width=viewport_width>0?viewport_width:360;collect_styles(root);apply_rules(root);apply_pseudo_nodes(root);
    free_pseudo_rules();
    while(rules){Rule*n=rules->next;free(rules->selector);free(rules->declarations);free(rules);rules=n;}
    pthread_mutex_unlock(&css_mutex);
}
