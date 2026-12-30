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
static int layout(Node*n,int x,int y,int avail);
static int layout_flex(Node*n,int innerx,int cy,int innerw) {
    int col=n->flex_direction==1, gap=col?n->row_gap:n->column_gap;
    int count=0; for(Node*c=n->first;c;c=c->next) if(!c->display_none&&c->display!=LITE_DISPLAY_NONE)count++;
    if(!count)return 0;
    if(col) {
        int yy=cy;
        for(Node*c=n->first;c;c=c->next) if(!c->display_none&&c->display!=LITE_DISPLAY_NONE) {
            int h=layout(c,innerx,yy,innerw); yy+=h+gap;
        }
        return yy-cy-gap;
    }
    int line_start=cy, line_h=0, x=innerx, used=0, line_count=0;
    Node *line_items[256]; int line_widths[256], nline=0, total_h=0;
    for(Node*c=n->first;c;c=c->next) {
        if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
        int desired=c->width>0?c->width:(c->width_percent>0?innerw*c->width_percent/100:0);
        if(desired<=0)desired=innerw/count;
        if(desired>innerw)desired=innerw;
        if(n->flex_wrap && nline>0 && x+desired>innerx+innerw) {
            int free_space=innerw-used;
            int offset=n->justify_content==1?free_space/2:n->justify_content==2?free_space:0;
            int extra=(n->justify_content==3&&nline>1)?free_space/(nline-1):0;
            int px=innerx+offset;
            for(int i=0;i<nline;i++){line_items[i]->x=px;px+=line_items[i]->w+gap+extra;}
            line_start+=line_h+n->row_gap; total_h+=line_h+n->row_gap;
            x=innerx;used=0;line_h=0;nline=0;
        }
        int h=layout(c,x,line_start,desired);
        if(nline<256){line_items[nline]=c;line_widths[nline]=c->w;nline++;}
        if(c->h>line_h)line_h=c->h;
        x+=c->w+gap; used+=c->w+gap;
    }
    if(nline) {
        int free_space=innerw-used+gap;
        int offset=n->justify_content==1?free_space/2:n->justify_content==2?free_space:0;
        int extra=(n->justify_content==3&&nline>1)?free_space/(nline-1):0;
        int px=innerx+offset;
        for(int i=0;i<nline;i++){line_items[i]->x=px;px+=line_items[i]->w+gap+extra;}
        total_h+=line_h;
    }
    return total_h;
}
static int layout_grid(Node*n,int innerx,int cy,int innerw) {
    int cols=n->grid_cols>0?n->grid_cols: n->grid_auto_cols>0?innerw/(n->grid_auto_cols+n->column_gap):2;
    if(cols<1)cols=1;if(cols>12)cols=12;
    int tracks[12], frsum=0, fixed=0;
    for(int i=0;i<cols;i++){frsum+=n->grid_fr[i];if(!n->grid_fr[i])fixed+=n->grid_tracks[i];}
    int gaps=n->column_gap*(cols-1), remaining=innerw-fixed-gaps;if(remaining<0)remaining=0;
    for(int i=0;i<cols;i++){
        tracks[i]=n->grid_fr[i]?(frsum?remaining*n->grid_fr[i]/frsum:remaining/cols):n->grid_tracks[i];
        if(tracks[i]<=0)tracks[i]=remaining/(cols?cols:1);
        if(tracks[i]<1)tracks[i]=1;
    }
    int row_heights[256]={0}, row_count=0, index=0, maxrow=0;
    Node *items[256]; int item_count=0;
    for(Node*c=n->first;c&&item_count<256;c=c->next)
        if(!c->display_none&&c->display!=LITE_DISPLAY_NONE)items[item_count++]=c;
    if(!item_count)return 0;
    int rows=(item_count+cols-1)/cols;
    if(rows>256)rows=256;
    for(int r=0;r<rows;r++)for(int col=0;col<cols;col++){
        int idx=n->grid_auto_flow?col*rows+r:r*cols+col;
        if(idx>=item_count)continue;
        Node*c=items[idx];
        int h=layout(c,innerx,cy,tracks[col]);
        c->w=tracks[col];
        if(h>row_heights[r])row_heights[r]=h;
    }
    int y=cy;
    for(int r=0;r<rows;r++){
        int x=innerx;
        for(int col=0;col<cols;col++){
            int idx=n->grid_auto_flow?col*rows+r:r*cols+col;
            if(idx<item_count){items[idx]->x=x;items[idx]->y=y;}
            x+=tracks[col]+n->column_gap;
        }
        y+=row_heights[r]+n->row_gap;
    }
    if(y>cy)y-=n->row_gap;
    return y-cy;
}
static int layout(Node*n,int x,int y,int avail) {
    if(n->display_none||n->display==LITE_DISPLAY_NONE){n->x=x;n->y=y;n->w=n->h=0;return 0;}
    int ml=n->margin_left,mr=n->margin_right,mt=n->margin_top,mb=n->margin_bottom;
    int pl=n->padding_left,pr=n->padding_right,pt=n->padding_top,pb=n->padding_bottom;
    n->x=x+ml;n->y=y+mt;n->w=n->width>0?n->width:avail-ml-mr;
    if(n->width_percent>0)n->w=avail*n->width_percent/100;
    if(n->min_width_percent>0&&n->w<avail*n->min_width_percent/100)n->w=avail*n->min_width_percent/100;
    if(n->max_width_percent>0&&n->w>avail*n->max_width_percent/100)n->w=avail*n->max_width_percent/100;
    if(n->max_width>0&&n->w>n->max_width)n->w=n->max_width;
    if(n->min_width>0&&n->w<n->min_width)n->w=n->min_width;
    if(n->w<1)n->w=1;
    if(!strcmp(n->tag,"#text")){n->w=avail;n->h=text_height(n->text,n->font_size,avail);return n->h+mt+mb;}
    int innerx=n->x+pl+n->border_width, innerw=n->w-pl-pr-2*n->border_width;
    if(innerw<1)innerw=1;
    n->content_x=innerx;n->content_y=n->y+pt+n->border_width;n->content_w=innerw;
    int cy=n->content_y, max_bottom=cy;
    if(n->display==LITE_DISPLAY_FLEX) {
        cy += layout_flex(n,innerx,cy,innerw);
    } else if(n->display==LITE_DISPLAY_GRID) {
        cy += layout_grid(n,innerx,cy,innerw);
    } else {
        int inline_x=innerx, inline_line_h=0;
        for(Node*c=n->first;c;c=c->next) {
            if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
            int isblock=block_tag(c->tag)||c->display==LITE_DISPLAY_BLOCK||c->display==LITE_DISPLAY_FLEX||c->display==LITE_DISPLAY_GRID;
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
    }
    n->content_h=cy-n->content_y;
    n->h=(cy-n->y)+pb+n->border_width+mb;
    if(n->height>0)n->h=n->height+pt+pb+2*n->border_width+mt+mb;
    if(n->h< n->font_size+pt+pb+2*n->border_width)n->h=n->font_size+pt+pb+2*n->border_width;
    if(n->position==LITE_POSITION_RELATIVE){n->x+=2;n->y+=2;}
    n->x+=n->translate_x; n->y+=n->translate_y;
    if(n->scale_x!=100){int nw=n->w*n->scale_x/100; n->x-=(nw-n->w)/2; n->w=nw;}
    if(n->scale_y!=100){int nh=n->h*n->scale_y/100; n->y-=(nh-n->h)/2; n->h=nh;}
    return n->h;
}
void layout_tree(Node*root,int viewport_width){if(!root)return;layout(root,0,0,viewport_width);}
