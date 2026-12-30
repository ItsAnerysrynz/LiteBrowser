#include "lite_engine.h"
#include <string.h>
#include <ctype.h>
#include <stdint.h>

static _Thread_local int clip_x0, clip_y0, clip_x1, clip_y1;
static void rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t c) {
    if(!(c>>24)||w<=0||h<=0)return;
    int x2=x+w,y2=y+h;if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int j=y;j<y2;j++)for(int i=x;i<x2;i++)p[(size_t)j*W+i]=c;
}
static void blend_rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t c) {
    unsigned a=c>>24;if(a==255){rect(p,W,H,x,y,w,h,c);return;}if(!a)return;
    int x2=x+w,y2=y+h;if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int j=y;j<y2;j++)for(int i=x;i<x2;i++){uint32_t*d=&p[(size_t)j*W+i],old=*d;
        unsigned ia=255-a;unsigned r=(((c>>16)&255)*a+((old>>16)&255)*ia)/255;
        unsigned g=(((c>>8)&255)*a+((old>>8)&255)*ia)/255;
        unsigned b=((c&255)*a+(old&255)*ia)/255;*d=0xff000000u|(r<<16)|(g<<8)|b;}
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
    if(!shape){switch(cp){case ' ':case '\t':return;case '.':shape=dot;break;case ',':shape=comma;break;case ':':shape=colon;break;case ';':shape=semi;break;case '!':shape=bang;break;case '?':shape=question;break;case '-':shape=dash;break;case '_':shape=under;break;case '/':shape=slash;break;case '(':shape=lpar;break;case ')':shape=rpar;break;case '+':shape=plus;break;case '=':shape=equal;break;default:rect(p,W,H,x,y,4*scale,6*scale,color);return;}}
    for(int col=0;col<5;col++)for(int row=0;row<7;row++)if(shape[col]&(1<<row))rect(p,W,H,x+col*scale,y+row*scale,scale,scale,color);
}
static void text(uint32_t*p,int W,int H,int x,int y,int maxx,const char*s,uint32_t color,int fs,int weight) {
    int scale=fs>=25?3:fs>=17?2:1,cw=6*scale,lh=9*scale,start=x;
    const unsigned char*q=(const unsigned char*)(s?s:"");
    while(*q){int cp=utf8_next(&q);if(cp=='\r')continue;int advance=cw;
        if(cp=='i'||cp=='l'||cp=='I'||cp=='!'||cp=='.'||cp==','||cp==':'||cp==';'||cp==' '||cp=='\''||cp=='|')advance=(3*scale>cw/2?3*scale:cw/2);
        else if(cp=='m'||cp=='w'||cp=='M'||cp=='W'||cp=='@'||cp=='%')advance=cw+2*scale;
        else if(cp>=0x2e80)advance=fs;
        if(cp=='\n'||(x+advance>maxx&&x>start)){y+=lh;x=start;if(cp=='\n')continue;}
        glyph(p,W,H,x,y,cp,color,scale);if(weight>=600)glyph(p,W,H,x+1,y,cp,color,scale);x+=advance;if(y>H)break;}
}
static void gradient_rect(uint32_t*p,int W,int H,int x,int y,int w,int h,uint32_t a,uint32_t b,int angle) {
    if(w<=0||h<=0)return;
    int ox=x,oy=y,x2=x+w,y2=y+h;
    if(x<clip_x0)x=clip_x0;if(y<clip_y0)y=clip_y0;if(x2>clip_x1)x2=clip_x1;if(y2>clip_y1)y2=clip_y1;
    if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int yy=y;yy<y2;yy++)for(int xx=x;xx<x2;xx++){
        int t=angle==90?(xx-ox)*255/(w?w:1):angle==0?(ox+w-xx)*255/(w?w:1):(yy-oy)*255/(h?h:1);
        if(t<0)t=0;if(t>255)t=255;
        unsigned aa=(a>>24)&255, ar=(a>>16)&255, ag=(a>>8)&255, ab=a&255;
        unsigned br=(b>>16)&255, bg=(b>>8)&255, bb=b&255;
        uint32_t c=(aa<<24)|(((ar*(255-t)+br*t)/255)<<16)|(((ag*(255-t)+bg*t)/255)<<8)|((ab*(255-t)+bb*t)/255);
        blend_rect(p,W,H,xx,yy,1,1,c);
    }
}
static int min_i(int a,int b){return a<b?a:b;}
static int max_i(int a,int b){return a>b?a:b;}
static void paint(Node*n,uint32_t*p,int W,int H) {
    for(Node*c=n->first;c;c=c->next){if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
        if(c->has_gradient)gradient_rect(p,W,H,c->x,c->y,c->w,c->h,c->gradient_start,c->gradient_end,c->gradient_angle);
        else if(c->background>>24)blend_rect(p,W,H,c->x,c->y,c->w,c->h,c->background);
        if(c->border_width>0){int b=c->border_width;rect(p,W,H,c->x,c->y,c->w,b,c->border_color);rect(p,W,H,c->x,c->y+c->h-b,c->w,b,c->border_color);rect(p,W,H,c->x,c->y,b,c->h,c->border_color);rect(p,W,H,c->x+c->w-b,c->y,b,c->h,c->border_color);}
        if(!strcmp(c->tag,"#text"))text(p,W,H,c->x+3,c->y+2,c->x+c->w-3,c->text,c->color,c->font_size,c->font_weight);
        int ox0=clip_x0,oy0=clip_y0,ox1=clip_x1,oy1=clip_y1;
        if(c->overflow!=0){int left=c->x+c->border_width,top=c->y+c->border_width;
            int right=c->x+c->w-c->border_width,bottom=c->y+c->h-c->margin_bottom-c->border_width;
            clip_x0=max_i(clip_x0,left);clip_y0=max_i(clip_y0,top);clip_x1=min_i(clip_x1,right);clip_y1=min_i(clip_y1,bottom);
        }
        if(clip_x1>clip_x0&&clip_y1>clip_y0)paint(c,p,W,H);
        clip_x0=ox0;clip_y0=oy0;clip_x1=ox1;clip_y1=oy1;
    }
}
void render_bitmap(Node*root,uint32_t*pixels,int width,int height) {
    for(size_t i=0;i<(size_t)width*height;i++)pixels[i]=0xffffffffu;
    clip_x0=0;clip_y0=0;clip_x1=width;clip_y1=height;
    paint(root,pixels,width,height);
}
