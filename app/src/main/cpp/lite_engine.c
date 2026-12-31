#include <jni.h>
#include <android/bitmap.h>
#include <stdlib.h>
#include <string.h>
#include "lite_engine.h"
static void sync_color_scheme(JNIEnv *env,jobject activity) {
 jclass cls=(*env)->GetObjectClass(env,activity);
 jmethodID getResources=(*env)->GetMethodID(env,cls,"getResources","()Landroid/content/res/Resources;");
 if(!getResources)return;jobject resources=(*env)->CallObjectMethod(env,activity,getResources);if(!resources)return;
 jclass rcls=(*env)->GetObjectClass(env,resources);
 jmethodID getConfiguration=(*env)->GetMethodID(env,rcls,"getConfiguration","()Landroid/content/res/Configuration;");
 if(!getConfiguration)return;jobject config=(*env)->CallObjectMethod(env,resources,getConfiguration);if(!config)return;
 jclass ccls=(*env)->GetObjectClass(env,config);jfieldID uiMode=(*env)->GetFieldID(env,ccls,"uiMode","I");
 if(uiMode){jint mode=(*env)->GetIntField(env,config,uiMode);css_set_color_scheme((mode&0x30)==0x20);}
 (*env)->DeleteLocalRef(env,ccls);(*env)->DeleteLocalRef(env,config);(*env)->DeleteLocalRef(env,rcls);(*env)->DeleteLocalRef(env,resources);(*env)->DeleteLocalRef(env,cls);
}

static void draw_native_text(JNIEnv *env,jobject canvas,jobject paint,Node *node,int inherited_alpha) {
    if(!node||(*env)->PushLocalFrame(env,48)<0)return;
    jclass paint_cls=(*env)->GetObjectClass(env,paint);
    jmethodID set_color=(*env)->GetMethodID(env,paint_cls,"setColor","(I)V");
    jmethodID set_size=(*env)->GetMethodID(env,paint_cls,"setTextSize","(F)V");
    jmethodID set_typeface=(*env)->GetMethodID(env,paint_cls,"setTypeface","(Landroid/graphics/Typeface;)Landroid/graphics/Typeface;");
    jmethodID set_bold=(*env)->GetMethodID(env,paint_cls,"setFakeBoldText","(Z)V");
    jmethodID set_skew=(*env)->GetMethodID(env,paint_cls,"setTextSkewX","(F)V");
    jmethodID set_spacing=(*env)->GetMethodID(env,paint_cls,"setLetterSpacing","(F)V");
    jmethodID set_variation=NULL;
    jclass version_cls=(*env)->FindClass(env,"android/os/Build$VERSION");
    jfieldID sdk_field=(*env)->GetStaticFieldID(env,version_cls,"SDK_INT","I");
    jint sdk=(*env)->GetStaticIntField(env,version_cls,sdk_field);
    if(sdk>=26)set_variation=(*env)->GetMethodID(env,paint_cls,"setFontVariationSettings","(Ljava/lang/String;)Z");
    (*env)->DeleteLocalRef(env,version_cls);
    jmethodID break_text=(*env)->GetMethodID(env,paint_cls,"breakText","(Ljava/lang/String;ZF[F)I");
    jclass canvas_cls=(*env)->GetObjectClass(env,canvas);
    jmethodID draw_text=(*env)->GetMethodID(env,canvas_cls,"drawText","(Ljava/lang/String;IIFFLandroid/graphics/Paint;)V");
    jclass typeface_cls=(*env)->FindClass(env,"android/graphics/Typeface");
    jmethodID create_typeface=(*env)->GetStaticMethodID(env,typeface_cls,"create","(Ljava/lang/String;I)Landroid/graphics/Typeface;");
    jmethodID create_weighted_typeface=NULL;
    jclass version_cls2=(*env)->FindClass(env,"android/os/Build$VERSION");
    jfieldID sdk_field2=(*env)->GetStaticFieldID(env,version_cls2,"SDK_INT","I");
    jint sdk2=(*env)->GetStaticIntField(env,version_cls2,sdk_field2);
    if(sdk2>=28)create_weighted_typeface=(*env)->GetStaticMethodID(env,typeface_cls,"create","(Ljava/lang/String;IZ)Landroid/graphics/Typeface;");
    (*env)->DeleteLocalRef(env,version_cls2);
    for(Node *c=node->first;c;c=c->next) {
        if(c->display_none||c->display==LITE_DISPLAY_NONE)continue;
        int alpha=inherited_alpha*c->opacity/100;
        if(c->visibility&&c->tag&&strcmp(c->tag,"#text")==0&&c->text&&*c->text) {
            uint32_t color=c->color;int a=(int)((color>>24)*alpha/100);color=(color&0x00ffffffu)|((uint32_t)a<<24);
            (*env)->CallVoidMethod(env,paint,set_color,(jint)color);
            (*env)->CallVoidMethod(env,paint,set_size,(jfloat)c->font_size);
            (*env)->CallVoidMethod(env,paint,set_bold,(jboolean)(c->font_weight>=600));
            (*env)->CallVoidMethod(env,paint,set_skew,(jfloat)(c->font_italic?-0.25f:0.0f));
            (*env)->CallVoidMethod(env,paint,set_spacing,(jfloat)(c->letter_spacing/(float)(c->font_size>0?c->font_size:16)));
            const char *family=c->font_family&&*c->font_family?c->font_family:"sans-serif";
            char family_name[128]={0};size_t fi=0;while(family[fi]&&family[fi]!=','&&fi<sizeof(family_name)-1){if(family[fi]!='\''&&family[fi]!='"')family_name[fi]=family[fi];else family_name[fi]=' ';fi++;}
            while(fi&&family_name[fi-1]==' ')family_name[--fi]=0;
            jstring jfamily=(*env)->NewStringUTF(env,fi?family_name:"sans-serif");
            jobject typeface;
            if(create_weighted_typeface)typeface=(*env)->CallStaticObjectMethod(env,typeface_cls,create_weighted_typeface,jfamily,(jint)c->font_weight,(jboolean)c->font_italic);
            else typeface=(*env)->CallStaticObjectMethod(env,typeface_cls,create_typeface,jfamily,(jint)((c->font_weight>=600?1:0)|(c->font_italic?2:0)));
            if(typeface)(*env)->CallObjectMethod(env,paint,set_typeface,typeface);
            if(c->font_variation&&set_variation){jstring variation=(*env)->NewStringUTF(env,c->font_variation);(*env)->CallBooleanMethod(env,paint,set_variation,variation);(*env)->DeleteLocalRef(env,variation);}
            jstring text=(*env)->NewStringUTF(env,c->text);jsize len=(*env)->GetStringLength(env,text);jfloatArray measured=(*env)->NewFloatArray(env,1);
            int offset=0,line=0;float maxw=(float)(c->w>6?c->w-6:c->w);float lineheight=(float)(c->line_height>0?c->line_height:c->font_size*1.25f);
            const jchar *all_chars=(*env)->GetStringChars(env,text,NULL);
            while(offset<len&&line<256){jstring rest=(*env)->NewString(env,all_chars+offset,len-offset);
                jint count=(*env)->CallIntMethod(env,paint,break_text,rest,(jboolean)JNI_TRUE,maxw,measured);
                (*env)->DeleteLocalRef(env,rest);if(count<1)count=1;if(count>len-offset)count=len-offset;
                jstring part=(*env)->NewString(env,all_chars+offset,count);
                (*env)->CallVoidMethod(env,canvas,draw_text,part,0,count,(jfloat)(c->x+3),(jfloat)(c->y+2+c->font_size+line*lineheight),paint);
                (*env)->DeleteLocalRef(env,part);offset+=count;line++;
            }
            (*env)->ReleaseStringChars(env,text,all_chars);
            (*env)->DeleteLocalRef(env,measured);(*env)->DeleteLocalRef(env,text);(*env)->DeleteLocalRef(env,jfamily);if(typeface)(*env)->DeleteLocalRef(env,typeface);
        }
        draw_native_text(env,canvas,paint,c,alpha);
    }
    (*env)->DeleteLocalRef(env,typeface_cls);(*env)->DeleteLocalRef(env,paint_cls);(*env)->DeleteLocalRef(env,canvas_cls);
    (*env)->PopLocalFrame(env,NULL);
}
static void overlay_android_text(JNIEnv *env,jobject bitmap,Node *root) {
    if(!root||(*env)->PushLocalFrame(env,16)<0)return;
    jclass canvas_cls=(*env)->FindClass(env,"android/graphics/Canvas");
    jmethodID canvas_ctor=(*env)->GetMethodID(env,canvas_cls,"<init>","(Landroid/graphics/Bitmap;)V");
    jobject canvas=(*env)->NewObject(env,canvas_cls,canvas_ctor,bitmap);
    jclass paint_cls=(*env)->FindClass(env,"android/graphics/Paint");
    jmethodID paint_ctor=(*env)->GetMethodID(env,paint_cls,"<init>","(I)V");
    jobject paint=(*env)->NewObject(env,paint_cls,paint_ctor,3);
    draw_native_text(env,canvas,paint,root,100);
    (*env)->DeleteLocalRef(env,paint);(*env)->DeleteLocalRef(env,canvas);(*env)->DeleteLocalRef(env,paint_cls);(*env)->DeleteLocalRef(env,canvas_cls);
    (*env)->PopLocalFrame(env,NULL);
}

static void collect_text(Node *x, char *out, size_t *n, size_t cap) {
    for (Node *c=x->first; c; c=c->next) {
        if (c->display_none) continue;
        if (c->text) {
            size_t l=strlen(c->text);
            if (*n+l+2<cap) { memcpy(out+*n,c->text,l); *n+=l; out[(*n)++]=' '; }
        } else collect_text(c,out,n,cap);
    }
}
JNIEXPORT jstring JNICALL
Java_id_litebrowser_MainActivity_nativeExtractText(JNIEnv *env,jobject thiz,jstring input){
 (void)thiz;if(!input||(*env)->GetStringUTFLength(env,input)>8*1024*1024)return (*env)->NewStringUTF(env,"");sync_color_scheme(env,thiz);const char*s=(*env)->GetStringUTFChars(env,input,0);if(!s)return (*env)->NewStringUTF(env,"");Node*r=dom_parse(s);css_apply(r,360); 
 char *out=(char*)calloc(1,65536);size_t n=0;
 if(out&&r)collect_text(r,out,&n,65536);jstring result=(*env)->NewStringUTF(env,out?out:"");free(out);dom_free(r);(*env)->ReleaseStringUTFChars(env,input,s);return result;
}
JNIEXPORT jobject JNICALL
Java_id_litebrowser_MainActivity_nativeRender(JNIEnv *env,jobject thiz,jstring input,jint width,jint height){
 (void)thiz;
 if(!input||(*env)->GetStringUTFLength(env,input)>8*1024*1024||width<1||height<1||width>4096||height>8192||(uint64_t)width*(uint64_t)height>16777216ULL)return NULL;
 sync_color_scheme(env,thiz);
 const char*s=(*env)->GetStringUTFChars(env,input,0);
 if(!s)return NULL;
 Node*root=dom_parse(s);
 if(!root){(*env)->ReleaseStringUTFChars(env,input,s);return NULL;}
 css_apply(root,width);layout_tree(root,width);
 jclass bmpCls=(*env)->FindClass(env,"android/graphics/Bitmap");
 jclass cfgCls=(*env)->FindClass(env,"android/graphics/Bitmap$Config");
 if(!bmpCls||!cfgCls){dom_free(root);(*env)->ReleaseStringUTFChars(env,input,s);return NULL;}
 jfieldID argb=(*env)->GetStaticFieldID(env,cfgCls,"ARGB_8888","Landroid/graphics/Bitmap$Config;");
 jobject config=argb?(*env)->GetStaticObjectField(env,cfgCls,argb):NULL;
 jmethodID create=(*env)->GetStaticMethodID(env,bmpCls,"createBitmap","(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
 jobject bitmap=(config&&create)?(*env)->CallStaticObjectMethod(env,bmpCls,create,width,height,config):NULL;
 if((*env)->ExceptionCheck(env)){(*env)->ExceptionClear(env);bitmap=NULL;}
 if(bitmap){AndroidBitmapInfo info;void *pixels=NULL;
   if(AndroidBitmap_getInfo(env,bitmap,&info)==ANDROID_BITMAP_RESULT_SUCCESS&&AndroidBitmap_lockPixels(env,bitmap,&pixels)==ANDROID_BITMAP_RESULT_SUCCESS){
     lite_set_native_text_overlay(1);
     render_bitmap_stride(root,(uint32_t*)pixels,width,height,(int)(info.stride/sizeof(uint32_t)));
     AndroidBitmap_unlockPixels(env,bitmap);
     overlay_android_text(env,bitmap,root);
     lite_set_native_text_overlay(0);
   }else bitmap=NULL;
 }
 if(config)(*env)->DeleteLocalRef(env,config);
 if(cfgCls)(*env)->DeleteLocalRef(env,cfgCls);
 if(bmpCls)(*env)->DeleteLocalRef(env,bmpCls);
 dom_free(root);(*env)->ReleaseStringUTFChars(env,input,s);return bitmap;
}

JNIEXPORT jint JNICALL
Java_id_litebrowser_MainActivity_nativeMeasureHeight(JNIEnv *env,jobject thiz,jstring input,jint width){
 (void)thiz;if(!input||(*env)->GetStringUTFLength(env,input)>8*1024*1024||width<1||width>4096)return 1;sync_color_scheme(env,thiz);
 const char*s=(*env)->GetStringUTFChars(env,input,0);if(!s)return 1;
 Node*root=dom_parse(s);css_apply(root,width);layout_tree(root,width);
 int height=root?root->h:1;
 if(root){for(Node*c=root->first;c;c=c->next){int bottom=c->y+c->h;if(bottom>height)height=bottom;}}
 if(height<1)height=1;if(height>8192)height=8192;
 dom_free(root);if(s)(*env)->ReleaseStringUTFChars(env,input,s);return height;
}
