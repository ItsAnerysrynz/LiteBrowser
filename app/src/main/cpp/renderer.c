#include "lite_engine.h"
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <math.h>

static _Thread_local int clip_x0, clip_y0, clip_x1, clip_y1;
static _Thread_local int render_stride;
static _Thread_local int native_text_overlay=0;
void lite_set_native_text_overlay(int enabled){native_text_overlay=enabled;}
static void rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t c) {
    if(!(c>>24)||w<=0||h<=0)return;
    int x2=x+w,y2=y+h;if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int j=y;j<y2;j++)for(int i=x;i<x2;i++)p[(size_t)j*render_stride+i]=c;
}
static void blend_rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t c) {
    unsigned a=c>>24;if(a==255){rect(p,W,H,x,y,w,h,c);return;}if(!a)return;
    int x2=x+w,y2=y+h;if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int j=y;j<y2;j++)for(int i=x;i<x2;i++){uint32_t*d=&p[(size_t)j*render_stride+i],old=*d;
        unsigned ia=255-a;unsigned r=(((c>>16)&255)*a+((old>>16)&255)*ia)/255;
        unsigned g=(((c>>8)&255)*a+((old>>8)&255)*ia)/255;
        unsigned b=((c&255)*a+(old&255)*ia)/255;*d=0xff000000u|(r<<16)|(g<<8)|b;}
}
static uint32_t with_opacity(uint32_t color,int opacity) {
    if(opacity<0)opacity=0;if(opacity>100)opacity=100;
    unsigned a=(color>>24)*((unsigned)opacity)/100u;
    return (color&0x00ffffffu)|(a<<24);
}
static int rounded_inside(int px,int py,int x,int y,int w,int h,int radius) {
    if(w<=0||h<=0||px<x||py<y||px>=x+w||py>=y+h)return 0;
    if(radius<=0)return 1;
    int maxr=(w<h?w:h)/2;if(radius>maxr)radius=maxr;
    int cx=px<x+radius?x+radius-1:px>=x+w-radius?x+w-radius:px;
    int cy=py<y+radius?y+radius-1:py>=y+h-radius?y+h-radius:py;
    if(cx==px||cy==py)return 1;
    int dx=px-cx,dy=py-cy;return dx*dx+dy*dy<=radius*radius;
}
static void rounded_rect(uint32_t*p,int W,int H,int x,int y,int w,int h,int radius,uint32_t color) {
    if(!(color>>24)||w<=0||h<=0)return;
    int x0=x<clip_x0?clip_x0:x,y0=y<clip_y0?clip_y0:y;
    int x1=x+w>clip_x1?clip_x1:x+w,y1=y+h>clip_y1?clip_y1:y+h;
    if(x0<0)x0=0;if(y0<0)y0=0;if(x1>W)x1=W;if(y1>H)y1=H;
    for(int yy=y0;yy<y1;yy++)for(int xx=x0;xx<x1;xx++)
        if(rounded_inside(xx,yy,x,y,w,h,radius))blend_rect(p,W,H,xx,yy,1,1,color);
}
static const unsigned char font[36][5]={
{0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},{0x3e,0x41,0x49,0x49,0x7a},{0x7f,0x08,0x08,0x08,0x7f},{0x00,0x41,0x7f,0x41,0x00},{0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},{0x7f,0x02,0x0c,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},{0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},
{0x3e,0x51,0x49,0x45,0x3e},{0x00,0x42,0x7f,0x40,0x00},{0x62,0x51,0x49,0x49,0x46},{0x22,0x49,0x49,0x49,0x36},{0x18,0x14,0x12,0x7f,0x10},{0x2f,0x49,0x49,0x49,0x31},{0x3e,0x49,0x49,0x49,0x32},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},{0x26,0x49,0x49,0x49,0x3e}};
static int utf8_next(const unsigned char **s) {
    const unsigned char*p=*s;int cp;
    if(*p<0x80){cp=*p;*s=p+1;return cp;}
    if((*p&0xe0)==0xc0&&p[1]){cp=((p[0]&31)<<6)|(p[1]&63);*s=p+2;return cp;}
    if((*p&0xf0)==0xe0&&p[1]&&p[2]){cp=((p[0]&15)<<12)|((p[1]&63)<<6)|(p[2]&63);*s=p+3;return cp;}
    if((*p&0xf8)==0xf0&&p[1]&&p[2]&&p[3]){cp=((p[0]&7)<<18)|((p[1]&63)<<12)|((p[2]&63)<<6)|(p[3]&63);*s=p+4;return cp;}
    *s=p+1;return '?';
}
static void glyph(uint32_t*p,int W,int H,int x,int y,int cp,uint32_t color,int scale) {
    if(cp>='a'&&cp<='z')cp-=32;
    int idx=cp>='A'&&cp<='Z'?cp-'A':cp>='0'&&cp<='9'?26+cp-'0':-1;
    static const unsigned char dot[5]={0,0x60,0x60,0,0},comma[5]={0,0x60,0x60,0x20,0x40};
    static const unsigned char colon[5]={0,0x36,0x36,0,0},semi[5]={0,0x36,0x36,0x20,0x40};
    static const unsigned char bang[5]={0,0,0x5f,0,0},question[5]={0x02,0x01,0x51,0x09,0x06};
    static const unsigned char dash[5]={0x08,0x08,0x08,0x08,0x08},under[5]={0x40,0x40,0x40,0x40,0x40};
    static const unsigned char slash[5]={0x20,0x10,0x08,0x04,0x02},lpar[5]={0,0x1c,0x22,0x41,0};
    static const unsigned char rpar[5]={0,0x41,0x22,0x1c,0},plus[5]={0x08,0x08,0x3e,0x08,0x08};
    static const unsigned char equal[5]={0x14,0x14,0x14,0x14,0x14};
    const unsigned char *shape=idx>=0?font[idx]:NULL;
    if(!shape){switch(cp){case ' ':case '\t':return;case '.':shape=dot;break;case ',':shape=comma;break;case ':':shape=colon;break;case ';':shape=semi;break;case '!':shape=bang;break;case '?':shape=question;break;case '-':shape=dash;break;case '_':shape=under;break;case '/':shape=slash;break;case '(':shape=lpar;break;case ')':shape=rpar;break;case '+':shape=plus;break;case '=':shape=equal;break;default:blend_rect(p,W,H,x,y,4*scale,6*scale,color);return;}}
    for(int col=0;col<5;col++)for(int row=0;row<7;row++)if(shape[col]&(1<<row))blend_rect(p,W,H,x+col*scale,y+row*scale,scale,scale,color);
}
static void text(uint32_t*p,int W,int H,int x,int y,int maxx,const char*s,uint32_t color,int fs,int weight,int line_height,int letter_spacing) {
    int scale=fs>=25?3:fs>=17?2:1,cw=6*scale,lh=line_height>0?line_height:9*scale,start=x;
    const unsigned char*q=(const unsigned char*)(s?s:"");
    while(*q){int cp=utf8_next(&q);if(cp=='\r')continue;int advance=cw;
        if(cp=='i'||cp=='l'||cp=='I'||cp=='!'||cp=='.'||cp==','||cp==':'||cp==';'||cp==' '||cp=='\''||cp=='|')advance=(3*scale>cw/2?3*scale:cw/2);
        else if(cp=='m'||cp=='w'||cp=='M'||cp=='W'||cp=='@'||cp=='%')advance=cw+2*scale;
        else if(cp>=0x2e80)advance=fs;
        if(cp=='\n'||(x+advance>maxx&&x>start)){y+=lh;x=start;if(cp=='\n')continue;}
        glyph(p,W,H,x,y,cp,color,scale);if(weight>=600)glyph(p,W,H,x+1,y,cp,color,scale);x+=advance+letter_spacing;if(y>H)break;}
}
static void gradient_rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t a,uint32_t b,int angle,int radius) {
    if(w<=0||h<=0)return;
    int ox=x,oy=y,x2=x+w,y2=y+h;
    if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;
    if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    double rad=(double)angle*3.14159265358979323846/180.0,vx=sin(rad),vy=-cos(rad);
    double cx=ox+w/2.0,cy=oy+h/2.0;
    double p0=(0-cx)*vx+(0-cy)*vy,p1=(w-cx)*vx+(0-cy)*vy;
    double p2=(0-cx)*vx+(h-cy)*vy,p3=(w-cx)*vx+(h-cy)*vy;
    double lo=fmin(fmin(p0,p1),fmin(p2,p3)),hi=fmax(fmax(p0,p1),fmax(p2,p3));
    if(hi-lo<0.0001)hi=lo+1;
    for(int yy=y;yy<y2;yy++)for(int xx=x;xx<x2;xx++){
        double proj=(xx+0.5-cx)*vx+(yy+0.5-cy)*vy;int t=(int)((proj-lo)*255.0/(hi-lo));
        if(t<0)t=0;if(t>255)t=255;
        unsigned aa=(a>>24)&255,ar=(a>>16)&255,ag=(a>>8)&255,ab=a&255;
        unsigned br=(b>>16)&255,bg=(b>>8)&255,bb=b&255;
        uint32_t c=(aa<<24)|(((ar*(255-t)+br*t)/255)<<16)|(((ag*(255-t)+bg*t)/255)<<8)|((ab*(255-t)+bb*t)/255);
        if(rounded_inside(xx,yy,ox,oy,w,h,radius))blend_rect(p,W,H,xx,yy,1,1,c);
    }
}

static int min_i(int a,int b){return a<b?a:b;}
static int max_i(int a,int b){return a>b?a:b;}
static void paint(Node*n,uint32_t*p,int W,int H,int inherited_opacity) {
    for(Node*c=n->first;c;c=c->next){
        if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
        int opacity=inherited_opacity*c->opacity/100;
        int radius=c->border_radius;if(radius<0)radius=0;
        if(c->visibility){
            if(c->shadow_blur>0||c->shadow_x||c->shadow_y) {
                int blur=c->shadow_blur,layers=blur>0?blur:1;
                for(int i=layers;i>=0;i--) {
                    int spread=blur>0?i:0;
                    uint32_t shadow=with_opacity(c->shadow_color,opacity*(layers-i+1)/(layers+1));
                    rounded_rect(p,W,H,c->x+c->shadow_x-spread,c->y+c->shadow_y-spread,
                        c->w+spread*2,c->h+spread*2,radius+spread,shadow);
                }
            }
            if(c->border_width>0)rounded_rect(p,W,H,c->x,c->y,c->w,c->h,radius,with_opacity(c->border_color,opacity));
            int inset=c->border_width>0?c->border_width:0;
            int bx=c->x+inset,by=c->y+inset,bw=c->w-2*inset,bh=c->h-2*inset;
            int inner_radius=radius-inset;if(inner_radius<0)inner_radius=0;
            if(c->has_gradient)gradient_rect(p,W,H,bx,by,bw,bh,with_opacity(c->gradient_start,opacity),with_opacity(c->gradient_end,opacity),c->gradient_angle,inner_radius);
            else if(c->background>>24)rounded_rect(p,W,H,bx,by,bw,bh,inner_radius,with_opacity(c->background,opacity));
            if(!strcmp(c->tag,"#text") && !native_text_overlay) {
                uint32_t color=with_opacity(c->color,opacity);
                int lh=c->line_height>0?c->line_height:(c->font_size>=25?27:c->font_size>=17?18:9);
                text(p,W,H,c->x+3,c->y+2,c->x+c->w-3,c->text,color,c->font_size,c->font_weight,lh,c->letter_spacing);
            }
        }
        int ox0=clip_x0,oy0=clip_y0,ox1=clip_x1,oy1=clip_y1;
        if(c->overflow!=0){int left=c->x+c->border_width,top=c->y+c->border_width;
            int right=c->x+c->w-c->border_width,bottom=c->y+c->h-c->margin_bottom-c->border_width;
            clip_x0=max_i(clip_x0,left);clip_y0=max_i(clip_y0,top);clip_x1=min_i(clip_x1,right);clip_y1=min_i(clip_y1,bottom);
        }
        if(clip_x1>clip_x0&&clip_y1>clip_y0)paint(c,p,W,H,opacity);
        clip_x0=ox0;clip_y0=oy0;clip_x1=ox1;clip_y1=oy1;
    }
}

void render_bitmap_stride(Node*root,uint32_t*pixels,int width,int height,int stride) {
    if(!root||!pixels||width<=0||height<=0||stride<width)return;
    render_stride=stride;
    for(int y=0;y<height;y++)for(int x=0;x<width;x++)pixels[(size_t)y*stride+x]=0xffffffffu;
    clip_x0=0;clip_y0=0;clip_x1=width;clip_y1=height;
    paint(root,pixels,width,height,100);
}

void render_bitmap(Node*root,uint32_t*pixels,int width,int height) {
    render_bitmap_stride(root,pixels,width,height,width);
}
