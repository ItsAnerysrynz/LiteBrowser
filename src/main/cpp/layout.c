#include "lite_engine.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdlib.h>

static int block_tag(const char*t) {
    return !strcasecmp(t,"html")||!strcasecmp(t,"body")||!strcasecmp(t,"div")||
    !strcasecmp(t,"p")||!strcasecmp(t,"h1")||!strcasecmp(t,"h2")||!strcasecmp(t,"h3")||
    !strcasecmp(t,"h4")||!strcasecmp(t,"h5")||!strcasecmp(t,"h6")||!strcasecmp(t,"section")||
    !strcasecmp(t,"article")||!strcasecmp(t,"header")||!strcasecmp(t,"footer")||
    !strcasecmp(t,"main")||!strcasecmp(t,"ul")||!strcasecmp(t,"ol")||!strcasecmp(t,"li")||
    !strcasecmp(t,"blockquote")||!strcasecmp(t,"pre")||!strcasecmp(t,"form")||!strcasecmp(t,"nav");
}
static int text_height(const char*s,int fs,int maxw) {
    int cw=fs*3/5;if(cw<5)cw=5;int cols=maxw/cw;if(cols<1)cols=1;
    int lines=1,col=0;for(;s&&*s;s++){if(*s=='\n'){lines++;col=0;continue;}if(col>=cols){lines++;col=0;}col++;}
    return lines*(fs+fs/3+3);
}
static int layout(Node*n,int x,int y,int avail) {
    if(n->display_none||n->display==LITE_DISPLAY_NONE){n->x=x;n->y=y;n->w=n->h=0;return 0;}
    int ml=n->margin_left,mr=n->margin_right,mt=n->margin_top,mb=n->margin_bottom;
    int pl=n->padding_left,pr=n->padding_right,pt=n->padding_top,pb=n->padding_bottom;
    n->x=x+ml;n->y=y+mt;n->w=n->width>0?n->width:avail-ml-mr;
    if(n->max_width>0&&n->w>n->max_width)n->w=n->max_width;
    if(n->min_width>0&&n->w<n->min_width)n->w=n->min_width;
    if(n->w<1)n->w=1;
    if(!strcmp(n->tag,"#text")){n->w=avail;n->h=text_height(n->text,n->font_size,avail);return n->h+mt+mb;}
    int innerx=n->x+pl+n->border_width, innerw=n->w-pl-pr-2*n->border_width;
    if(innerw<1)innerw=1;
    n->content_x=innerx;n->content_y=n->y+pt+n->border_width;n->content_w=innerw;
    int cy=n->content_y, max_bottom=cy;
    int inline_x=innerx, inline_line_h=0;
    for(Node*c=n->first;c;c=c->next) {
        if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
        int isblock=block_tag(c->tag)||c->display==LITE_DISPLAY_BLOCK;
        if(isblock){if(inline_line_h){cy+=inline_line_h;inline_line_h=0;inline_x=innerx;}
            int bh=layout(c,innerx,cy,innerw);cy+=bh;max_bottom=cy;
        } else {
            int cw=layout(c,inline_x,cy,innerw-(inline_x-innerx));
            if(c->w>0&&inline_x+c->w>innerx+innerw&&inline_x>innerx){cy+=inline_line_h;inline_x=innerx;cw=layout(c,inline_x,cy,innerw);}
            inline_x+=c->w+4;if(c->h>inline_line_h)inline_line_h=c->h;
            if(cw>inline_line_h)inline_line_h=cw;
        }
    }
    if(inline_line_h)cy+=inline_line_h;
    n->content_h=cy-n->content_y;
    n->h=(cy-n->y)+pb+n->border_width+mb;
    if(n->height>0)n->h=n->height+pt+pb+2*n->border_width+mt+mb;
    if(n->h< n->font_size+pt+pb+2*n->border_width)n->h=n->font_size+pt+pb+2*n->border_width;
    if(n->position==LITE_POSITION_RELATIVE){n->x+=2;n->y+=2;}
    return n->h;
}
void layout_tree(Node*root,int viewport_width){if(!root)return;layout(root,0,0,viewport_width);}
