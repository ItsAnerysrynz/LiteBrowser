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

int main(void) {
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


 /* Flex wrapping creates separate rows instead of shrinking all items onto one line. */
 root=dom_parse("<style>.wrap{display:flex;flex-wrap:wrap;width:130px;column-gap:5px;row-gap:7px}.wrap>i{flex:0 0 60px;height:18px}</style><div class='wrap'><i>A</i><i>B</i><i>C</i></div>");
 css_apply(root,180);layout_tree(root,180);
 Node *wrapped=dom_query_selector(root,".wrap"),*first_item=dom_query_selector(root,"i"),*third_item=first_item?first_item->next->next:NULL;
 assert(wrapped&&first_item&&third_item&&third_item->y>first_item->y);
 dom_free(root);

 /* Proportional UTF-8 text measurement: narrow and wide glyphs differ. */
 root=dom_parse("<div><span id='n'>iiiiiiii</span><span id='w'>WWWWWWWW</span><span id='u'>Halo 世界</span></div>");
 css_apply(root,360);layout_tree(root,360);
 Node *narrow=dom_get_element_by_id(root,"n"),*wide=dom_get_element_by_id(root,"w"),*unicode=dom_get_element_by_id(root,"u");
 assert(narrow&&wide&&unicode&&narrow->first&&wide->first&&wide->first->w>narrow->first->w&&unicode->first&&unicode->first->h>0);
 dom_free(root);
 puts("LITE engine smoke test: PASS");return 0;
}
