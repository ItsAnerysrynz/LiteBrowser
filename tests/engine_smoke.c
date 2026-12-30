#include "../app/src/main/cpp/lite_engine.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void) {
 const char *html="<html><head><style>p{color:#ff0000;margin:4px} .note{padding:8px} #hero{background:#eeeeee}</style></head><body><p id='hero' class='note'>Hello <b>world</b></p></body></html>";
 Node *root=dom_parse(html);assert(root);css_apply(root);layout_tree(root,360);
 Node *body=root->first;while(body&&strcmp(body->tag,"html"))body=body->next;assert(body);
 Node *p=body->first;while(p&&strcmp(p->tag,"body"))p=p->next;assert(p);
 p=p->first;while(p&&strcmp(p->tag,"p"))p=p->next;assert(p);
 assert(p->background==0xffeeeeeeu);assert(p->padding==8);assert(p->margin_top==4);
 assert(p->h>0&&p->w>0);
 dom_free(root);puts("LITE engine smoke test: PASS");return 0;
}
