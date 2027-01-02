#include "../app/src/main/cpp/lite_engine.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static int event_log[8], event_count;
static void record_capture(LiteEvent *e, void *u) {
    (void)e; event_log[event_count++]=*(int*)u;
}
static void record_once(LiteEvent *e, void *u) {
    (void)e; event_log[event_count++]=*(int*)u;
}
static void remove_current_listeners(LiteEvent *e, void *u) {
    (void)u;dom_remove_all_event_listeners(e->current_target);
}

int main(void) {
 char *oversized = malloc(8u * 1024u * 1024u + 2u);
 assert(oversized);
 memset(oversized, 'x', 8u * 1024u * 1024u + 1u);
 oversized[8u * 1024u * 1024u + 1u] = 0;
 assert(dom_parse(oversized) == NULL);
 free(oversized);
 const char *html="<html><head><style>p{color:#ff0000;margin:4px} .note{padding:8px} #hero{background:#eeeeee}</style></head><body><p id='hero' class='note'>Hello <b>world</b></p></body></html>";
 Node *root=dom_parse(html);assert(root);css_apply(root,360);layout_tree(root,360);
 Node *body=root->first;while(body&&strcmp(body->tag,"html"))body=body->next;assert(body);
 Node *p=body->first;while(p&&strcmp(p->tag,"body"))p=p->next;assert(p);
 p=p->first;while(p&&strcmp(p->tag,"p"))p=p->next;assert(p);
 assert(p->background==0xffeeeeeeu);assert(p->padding==8);assert(p->margin_top==4);
 assert(p->h>0&&p->w>0);
 dom_free(root);
 const char *responsive="<style>.wrap{display:flex;gap:10px}.item{background:#eeeeee}@media (max-width:400px){.wrap{display:grid;grid-template-columns:repeat(2, 1fr);}}</style><div class='wrap'><div class='item'>A</div><div class='item'>B</div></div>";
 root=dom_parse(responsive);css_apply(root,360);layout_tree(root,360);
 Node *wrap=root->first;while(wrap&&strcmp(wrap->tag,"div"))wrap=wrap->next;
 assert(wrap&&wrap->display==LITE_DISPLAY_GRID&&wrap->grid_cols==2);
 assert(wrap->first&&wrap->first->w>0);dom_free(root);
 const char *advanced="<style>.flex{display:flex;flex-wrap:wrap;gap:5px}.flex .it{width:60px;height:20px}.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:4px}.card{--tone:#00ff00;background:linear-gradient(90deg,#ff0000,#0000ff);color:var(--tone);transform:translate(3px,4px) scale(1.1)}.card::before{content:'NEW';color:#ff0000}</style><div class='flex'><div class='it'>1</div><div class='it'>2</div><div class='it'>3</div></div><div class='grid'><div class='card'>X</div><div>Y</div><div>Z</div></div>";
 root=dom_parse(advanced);css_apply(root,320);layout_tree(root,320);
 Node *flex=root->first;while(flex&&!(flex->cls&&strstr(flex->cls,"flex")))flex=flex->next;
 assert(flex&&flex->flex_wrap==1);assert(flex->first&&flex->first->w>0);
 Node *grid=flex->next;while(grid&&!(grid->cls&&strstr(grid->cls,"grid")))grid=grid->next;
 assert(grid&&grid->grid_cols==3);
 Node *card=grid->first;assert(card&&card->has_gradient);
 assert(card->first&&card->first->text&&strcmp(card->first->text,"NEW")==0);
 assert(card->color==0xff00ff00u);assert(card->translate_x==3&&card->translate_y==4);
 dom_free(root);

 /* Modern stylesheet primitives: nested var() fallback, clamp()/min() math,
    alpha hex/rgb colors, media preference selection, and out-of-flow layout. */
 root=dom_parse("<style>:root{--fallback:#00ff00}.box{--space:clamp(1rem,4vw,3rem);padding:var(--space);color:var(--missing,var(--fallback));width:min(100% - 2 * 24px,1320px);background:rgba(255,0,0,.5)}@media (prefers-color-scheme:dark){.box{color:#ffffff}}.anchor{position:relative;width:100px;height:100px}.floating{position:absolute;top:10px;right:5px;width:20px;height:10px}</style><div class='box'></div><div class='anchor'><i class='floating'></i></div>");
 css_set_color_scheme(0);css_apply(root,320);layout_tree(root,320);
 Node *modern=dom_query_selector(root,".box");assert(modern&&modern->padding_top==16&&modern->w==304&&modern->content_w==272&&modern->color==0xff00ff00u);
 assert(modern->background==0x7fff0000u);
 Node *anchor=dom_query_selector(root,".anchor"),*floating=dom_query_selector(root,".floating");
 assert(anchor&&floating&&floating->x==anchor->content_x+75&&floating->y==anchor->content_y+10);
 css_set_color_scheme(1);css_apply(root,320);modern=dom_query_selector(root,".box");assert(modern&&modern->color==0xffffffffu);
 css_set_color_scheme(0);dom_free(root);
 root=dom_parse("<style>.mq{color:red}@media (width<=767px){.mq{color:blue}}@media (width>=768px) and (width<=959px){.mq{background:green}}</style><div class='mq'></div>");
 css_apply(root,700);Node *mq=dom_query_selector(root,".mq");assert(mq&&mq->color==0xff0000ffu);
 css_apply(root,800);mq=dom_query_selector(root,".mq");assert(mq&&mq->background==0xff008000u);
 dom_free(root);
 root=dom_parse("<style>.gradient{background-image:linear-gradient(120deg,rgba(236,74,79,.9) 0%,rgb(247,134,46) 100%);box-shadow:0 8px 24px rgba(22,33,58,.14)}</style><div class='gradient'></div>");
 css_apply(root,360);Node *gradient=dom_query_selector(root,".gradient");assert(gradient&&gradient->has_gradient&&gradient->gradient_angle==120);
 assert(gradient->shadow_x==0&&gradient->shadow_y==8&&gradient->shadow_blur==24&&gradient->shadow_color==0x2316213au);
 dom_free(root);

 /* Outline painting and generated pseudo-element attribute content. */
 root=dom_parse("<style>.focus:focus-visible{outline:1px solid #202124;outline-offset:-1px}.tip:after{content:attr(data-tooltip);display:inline-block;width:20px;height:10px;background:#ff0000}</style><button class='focus' data-lite-focus-visible='true'></button><span class='tip' data-tooltip='help'></span>");
 css_apply(root,120);layout_tree(root,120);
 Node *focus=dom_query_selector(root,".focus"),*tip=dom_query_selector(root,".tip");
 assert(focus&&focus->outline_width==1&&focus->outline_color==0xff202124u&&focus->outline_offset==-1);
 assert(tip&&tip->last&&tip->last->text&&strcmp(tip->last->text,"help")==0&&tip->last->background==0xffff0000u);
 dom_free(root);

 /* HTML declaration skipping, void elements, and common character references. */
 root=dom_parse("<!doctype html><html><body><p>A&amp;B &lt; C&nbsp; &#169;</p><img src='x.png'><input disabled /></body></html>");
 assert(root);Node *entity=dom_query_selector(root,"p");assert(entity);
 char *decoded=dom_text_content(entity);assert(decoded&&strcmp(decoded,"A&B < C\xc2\xa0 \xc2\xa9")==0);free(decoded);
 assert(dom_query_selector(root,"img")&&dom_query_selector(root,"input"));dom_free(root);

 /* Native DOM mutation, attributes, traversal, and selector smoke coverage. */
 root=dom_parse("<main id='app' data-mode='fast'><section class='panel'><p class='copy'>Hello <b>DOM</b></p></section></main>");
 assert(root);
 Node *app=dom_get_element_by_id(root,"app"); assert(app);
 assert(strcmp(dom_get_attribute(app,"data-mode"),"fast")==0);
 Node *copy=dom_query_selector(root,".copy"); assert(copy);
 char *content=dom_text_content(copy); assert(content&&strcmp(content,"Hello DOM")==0); free(content);
 assert(dom_set_attribute(copy,"aria-label","sample"));
 assert(strcmp(dom_get_attribute(copy,"aria-label"),"sample")==0);
 Node *all[4]; assert(dom_query_selector_all(root,"p.copy",all,4)==1 && all[0]==copy);
 Node *em=dom_create_element("em"); Node *txt=dom_create_text_node(" native");
 assert(em&&txt&&dom_append_child(em,txt)&&dom_append_child(copy,em));
 content=dom_text_content(copy); assert(content&&strcmp(content,"Hello DOM native")==0); free(content);
 assert(dom_remove_child(copy,em)); dom_free(em);
 assert(dom_set_text_content(copy,"updated"));
 content=dom_text_content(copy); assert(content&&strcmp(content,"updated")==0); free(content);
 assert(dom_remove_attribute(copy,"aria-label"));
 char *serialized=dom_serialize(root);assert(serialized&&strstr(serialized,"<main id=\"app\" data-mode=\"fast\">"));
 assert(strstr(serialized,"<p class=\"copy\">updated</p>"));free(serialized);
 dom_free(root);



 /* CSS selector combinators, structural pseudo-classes, specificity and !important. */
 root=dom_parse("<style>.box p{background-color:blue} .box > p:last-child{background-color:red} div > p:first-child{color:red} #priority{color:green} p{color:black!important}</style><div class='box'><p id='priority'>A</p><p>B</p></div>");
 css_apply(root,360);
 Node *priority=dom_get_element_by_id(root,"priority");
 assert(priority&&priority->background==0xff0000ffu);
 assert(priority->color==0xff000000u);
 Node *second=priority->next;
 assert(second&&second->background==0xffff0000u);
 assert(dom_query_selector(root,"div.box > p:last-child")==second);
 assert(dom_query_selector(root,".box > p:first-child + p")==second);
 Node *matches[4];assert(dom_query_selector_all(root,".box > p:nth-child(2)",matches,4)==1&&matches[0]==second);
 dom_free(root);

 /* CSS variables, declaration tokenization, @supports, selector state and nth formulas. */
 root=dom_parse("<style>.vars{--accent:#123456;--label:'left;right';color:var(--accent);width:calc(50% - 10px)} @supports (display: grid){.vars{display:grid}} .items>i:nth-child(2n+1){background:red} a:hover{color:blue}</style><div class='vars'></div><section class='items'><i>A</i><i>B</i><i>C</i><i>D</i></section><a href='#' data-lite-hover='true'>link</a>");
 css_apply(root,200);
 Node *vars=dom_query_selector(root,".vars"),*items=dom_query_selector(root,".items"),*link=dom_query_selector(root,"a");
 assert(vars&&vars->color==0xff123456u&&vars->display==LITE_DISPLAY_GRID&&vars->width==90);
 assert(items&&items->first&&items->first->background==0xffff0000u&&items->first->next->next->background==0xffff0000u);
 assert(link&&link->color==0xff0000ffu);
 dom_free(root);

 /* CSS comments and quoted delimiters do not split declaration or rule parsing. */
 root=dom_parse("<style>/* { ignored } */ .commented{content:'a;b}c'; /* x:y; */ color:rgb(1, 2, 3)}</style><div class='commented'></div>");
 css_apply(root,240);Node *commented=dom_query_selector(root,".commented");assert(commented&&commented->color==0xff010203u);dom_free(root);

 /* Reapplying CSS at another viewport clears stale media-query computed values. */
 root=dom_parse("<style>.responsive{color:black}@media (min-width: 500px){.responsive{color:red;width:80px}}</style><div class='responsive'></div>");
 css_apply(root,600);Node *responsive_node=dom_query_selector(root,".responsive");assert(responsive_node&&responsive_node->color==0xffff0000u&&responsive_node->width==80);
 css_apply(root,320);assert(responsive_node->color==0xff000000u&&responsive_node->width==0);dom_free(root);

 /* Event dispatch: capture -> target -> bubble, once listener is removed. */
 root=dom_create_element("root");
 Node *parent=dom_create_element("parent"), *target=dom_create_element("target");
 assert(dom_append_child(root,parent)&&dom_append_child(parent,target));
 int a=1,b=2,c=3;
 assert(dom_add_event_listener(root,"tap",record_capture,&a,1,0));
 assert(dom_add_event_listener(parent,"tap",record_capture,&b,0,0));
 assert(dom_add_event_listener(target,"tap",record_once,&c,0,1));
 LiteEvent ev={.type="tap",.bubbles=1,.cancelable=1};
 assert(dom_dispatch_event(target,&ev)==1);
 assert(event_count==3&&event_log[0]==1&&event_log[1]==3&&event_log[2]==2);
 event_count=0;
 assert(dom_dispatch_event(target,&ev)==1);
 assert(event_count==2&&event_log[0]==1&&event_log[1]==2);
 assert(dom_add_event_listener(target,"clear",remove_current_listeners,NULL,0,0));
 assert(dom_add_event_listener(target,"clear",record_once,&c,0,0));
 event_count=0;ev.type="clear";assert(dom_dispatch_event(target,&ev)==1);assert(event_count==0);
 dom_free(root);


 /* Box model: content-box and border-box sizing, margins, min/max height and overflow parsing. */
 root=dom_parse("<style>.content{width:100px;height:40px;padding:10px;border:2px solid red;margin:5px;box-sizing:content-box;overflow:hidden}.border{width:100px;height:40px;padding:10px;border:2px solid blue;box-sizing:border-box;min-height:30px;max-height:60px}</style><div class='content'></div><div class='border'></div>");
 css_apply(root,320);layout_tree(root,320);
 Node *content_box=dom_query_selector(root,".content"), *border=dom_query_selector(root,".border");
 assert(content_box&&content_box->x==5&&content_box->y==5);
 assert(content_box->w==124&&content_box->h==74&&content_box->content_w==100&&content_box->overflow==1);
 assert(border&&border->w==100&&border->h==40&&border->content_w==76);
 dom_free(root);


 /* overflow:hidden clips descendant painting to the element padding box. */
 root=dom_parse("<div style='width:20px;height:20px;overflow:hidden'><div style='width:60px;height:60px;background:red'></div></div>");
 css_apply(root,100);layout_tree(root,100);uint32_t pixels[100*100];render_bitmap(root,pixels,100,100);
 assert(pixels[10*100+10]==0xffff0000u);
 assert(pixels[40*100+40]==0xffffffffu);
 dom_free(root);

 /* Inline formatting wraps adjacent text/inline nodes within available line width. */
 root=dom_parse("<div style='width:60px'><span>ABCDEFGHIJ</span><span>KLMNOPQRST</span></div>");
 css_apply(root,120);layout_tree(root,120);
 Node *inline_box=dom_query_selector(root,"div");assert(inline_box&&inline_box->content_h>0);
 dom_free(root);


 /* Flex grow/shrink/basis and cross-axis alignment. */
 root=dom_parse("<div class='row'><div class='a'>A</div><div class='b'>B</div></div><style>.row{display:flex;width:300px;align-items:center;gap:10px}.a{flex:1 1 80px;height:20px}.b{flex:2 1 80px;height:30px}</style>");
 css_apply(root,360);layout_tree(root,360);
 Node *row=dom_query_selector(root,".row"),*flex_a=dom_query_selector(root,".a"),*bb=dom_query_selector(root,".b");
 assert(row&&flex_a&&bb&&flex_a->w>0&&bb->w>0);assert(flex_a->w+bb->w+10<=row->content_w+2);assert(bb->w>flex_a->w);assert(flex_a->y>=row->content_y);
 dom_free(root);


 /* Flex reverse directions preserve item sizes while reversing visual order. */
 root=dom_parse("<style>.reverse{display:flex;flex-direction:row-reverse;width:200px}.reverse>i{width:30px;height:10px}</style><div class='reverse'><i id='ra'>A</i><i id='rb'>B</i></div>");
 css_apply(root,240);layout_tree(root,240);Node *ra=dom_get_element_by_id(root,"ra"),*rb=dom_get_element_by_id(root,"rb");
 assert(ra&&rb&&ra->x>rb->x);dom_free(root);

 /* Flex wrapping creates separate rows instead of shrinking all items onto one line. */
 root=dom_parse("<style>.wrap{display:flex;flex-wrap:wrap;width:130px;column-gap:5px;row-gap:7px}.wrap>i{flex:0 0 60px;height:18px}</style><div class='wrap'><i>A</i><i>B</i><i>C</i></div>");
 css_apply(root,180);layout_tree(root,180);
 Node *wrapped=dom_query_selector(root,".wrap"),*first_item=dom_query_selector(root,"i"),*third_item=first_item?first_item->next->next:NULL;
 assert(wrapped&&first_item&&third_item&&third_item->y>first_item->y);
 dom_free(root);

 /* Rounded corners, alpha opacity, and shadow paint are handled by the native rasterizer. */
 root=dom_parse("<style>.round{width:40px;height:40px;background:#ff0000;border-radius:12px;opacity:.5;box-shadow:3px 4px 5px #000000}</style><div class='round'></div>");
 css_apply(root,100);layout_tree(root,100);uint32_t rounded_pixels[100*100];render_bitmap(root,rounded_pixels,100,100);
 Node *rounded=dom_query_selector(root,".round");assert(rounded&&rounded->border_radius==12&&rounded->opacity==50&&rounded->shadow_blur==5);
 assert(rounded_pixels[rounded->y*100+rounded->x]==0xffffffffu);
 assert(rounded_pixels[(rounded->y+20)*100+(rounded->x+20)]!=0xffff0000u);
 dom_free(root);

 /* Proportional UTF-8 text measurement: narrow and wide glyphs differ. */
 root=dom_parse("<div><span id='n'>iiiiiiii</span><span id='w'>WWWWWWWW</span><span id='u'>Halo 世界</span></div>");
 css_apply(root,360);layout_tree(root,360);
 Node *narrow=dom_get_element_by_id(root,"n"),*wide=dom_get_element_by_id(root,"w"),*unicode=dom_get_element_by_id(root,"u");
 assert(narrow&&wide&&unicode&&narrow->first&&wide->first&&wide->first->w>narrow->first->w&&unicode->first&&unicode->first->h>0);
 dom_free(root);

 root=dom_parse("<div style='width:5px;height:5px;background:#ff0000'></div>");
 css_apply(root,5);layout_tree(root,5);uint32_t padded[4*8];
 for(size_t i=0;i<sizeof(padded)/sizeof(padded[0]);i++)padded[i]=0x12345678u;
 render_bitmap_stride(root,padded,5,4,8);
 for(int y=0;y<4;y++)for(int x=5;x<8;x++)assert(padded[y*8+x]==0x12345678u);
 dom_free(root);

 char deep[4096];size_t deep_len=0;
 for(int i=0;i<300;i++)deep_len+=(size_t)sprintf(deep+deep_len,"<div>");
 for(int i=0;i<300;i++)deep_len+=(size_t)sprintf(deep+deep_len,"</div>");
 root=dom_parse(deep);assert(root&&root->first);dom_free(root);

 for(int i=0;i<200;i++){
     root=dom_parse("<style>.stress{display:flex;gap:4px}.stress:before{content:'x'}</style><div class='stress'><span>one</span><span>two</span></div>");
     assert(root);css_apply(root,320);layout_tree(root,320);dom_free(root);
 }

 /* Native Android text metadata: device typeface family and variable-font axes. */
 root=dom_parse("<style>.device-font{font-family:'Noto Sans',sans-serif;font-weight:650;font-variation-settings:'wght' 650, 'wdth' 92}</style><p class='device-font'>Unicode 世界</p>");
 css_apply(root,320);Node *device_font=dom_query_selector(root,".device-font");
 assert(device_font&&device_font->font_family&&strstr(device_font->font_family,"Noto Sans"));
 assert(device_font->font_weight==650&&device_font->font_variation&&strstr(device_font->font_variation,"wdth"));
 assert(device_font->first&&device_font->first->font_family&&device_font->first->font_variation);
 dom_free(root);
 puts("LITE engine smoke test: PASS");return 0;
}
