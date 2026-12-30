#include "lite_engine.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static char *dup_range(const char *s, size_t n) {
    char *p=(char*)calloc(n+1,1); if(p) memcpy(p,s,n); return p;
}
static int ci_eq(const char *a,const char *b) {
    if(!a||!b)return 0; while(*a&&*b){if(tolower((unsigned char)*a++)!=tolower((unsigned char)*b++))return 0;} return *a==*b;
}
static Node *node_new(const char *tag) {
    Node *n=(Node*)calloc(1,sizeof(Node)); if(!n)return NULL;
    n->tag=strdup(tag?tag:""); n->color=0xff202124; n->background=0x00000000; n->font_size=16; return n;
}
static void add_child(Node *p,Node *c){ c->parent=p; if(p->last)p->last->next=c; else p->first=c; p->last=c; }
static char *attr_value(const char *s,const char *key) {
    size_t k=strlen(key);
    while(*s){while(isspace((unsigned char)*s)||*s=='/')s++; if(!*s||*s=='>')break;
        const char *a=s; while(*s&&!isspace((unsigned char)*s)&&*s!='='&&*s!='>')s++;
        size_t al=s-a; while(isspace((unsigned char)*s))s++;
        if(*s=='='){s++;while(isspace((unsigned char)*s))s++; char q=0;if(*s=='"'||*s=='\'')q=*s++;
            const char *v=s; if(q){while(*s&&*s!=q)s++;}else{while(*s&&!isspace((unsigned char)*s)&&*s!='>')s++;}
            if(al==k&&strncasecmp(a,key,k)==0)return dup_range(v,(size_t)(s-v)); if(q&&*s)s++;
        } else if(al==k&&strncasecmp(a,key,k)==0)return strdup("");
    } return NULL;
}
static int is_void(const char *t){return ci_eq(t,"img")||ci_eq(t,"br")||ci_eq(t,"hr")||ci_eq(t,"meta")||ci_eq(t,"link")||ci_eq(t,"input")||ci_eq(t,"area")||ci_eq(t,"source")||ci_eq(t,"wbr");}
Node *dom_parse(const char *html) {
    Node *root=node_new("document"), *cur=root; const char *p=html;
    while(p&&*p){
        if(*p=='<'){
            if(!strncmp(p,"<!--",4)){const char *e=strstr(p+4,"-->");p=e?e+3:p+4;continue;}
            const char *e=strchr(p,'>'); if(!e)break;
            if(p[1]=='/'){
                const char *a=p+2;while(a<e&&isspace((unsigned char)*a))a++;
                const char *b=a;while(b<e&&!isspace((unsigned char)*b)&&*b!='>')b++;
                char *closing=dup_range(a,(size_t)(b-a));
                Node *scan=cur;while(scan&&scan->parent&&!ci_eq(scan->tag,closing))scan=scan->parent;
                if(scan&&scan->parent)cur=scan->parent;
                free(closing);p=e+1;continue;
            }
            const char *q=p+1; while(q<e&&isspace((unsigned char)*q))q++; const char *ts=q;
            while(q<e&&!isspace((unsigned char)*q)&&*q!='/'&&*q!='>')q++;
            if(q==ts){p=e+1;continue;}
            char *tag=dup_range(ts,(size_t)(q-ts)); Node *n=node_new(tag); free(tag);
            n->id=attr_value(q,"id"); n->cls=attr_value(q,"class"); n->style=attr_value(q,"style");
            n->src=attr_value(q,"src"); n->alt=attr_value(q,"alt");
            add_child(cur,n);
            if(!is_void(n->tag)&&!(e>p&&e[-1]=='/'))cur=n;
            p=e+1;
        } else {
            const char *e=strchr(p,'<'); if(!e)e=p+strlen(p);
            int nonspace=0; for(const char *t=p;t<e;t++)if(!isspace((unsigned char)*t)){nonspace=1;break;}
            if(nonspace){Node *n=node_new("#text"); n->text=dup_range(p,(size_t)(e-p)); add_child(cur,n);}
            p=e;
        }
    }
    return root;
}
void dom_free(Node *n){if(!n)return;Node*c=n->first;while(c){Node*x=c->next;dom_free(c);c=x;}free(n->tag);free(n->text);free(n->id);free(n->cls);free(n->style);free(n->src);free(n->alt);free(n);}
