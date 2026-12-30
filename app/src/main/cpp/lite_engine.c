#include <jni.h>
#include <android/bitmap.h>
#include <stdlib.h>
#include <string.h>
#include "lite_engine.h"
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
 (void)thiz;const char*s=(*env)->GetStringUTFChars(env,input,0);Node*r=dom_parse(s?s:"");css_apply(r,360); 
 char *out=(char*)calloc(1,65536);size_t n=0;
 collect_text(r,out,&n,65536);jstring result=(*env)->NewStringUTF(env,out);free(out);dom_free(r);if(s)(*env)->ReleaseStringUTFChars(env,input,s);return result;
}
JNIEXPORT jobject JNICALL
Java_id_litebrowser_MainActivity_nativeRender(JNIEnv *env,jobject thiz,jstring input,jint width,jint height){
 (void)thiz;if(width<1||height<1||width>4096||height>8192)return NULL;
 jclass bmpCls=(*env)->FindClass(env,"android/graphics/Bitmap");
 jclass cfgCls=(*env)->FindClass(env,"android/graphics/Bitmap$Config");
 jfieldID argb=(*env)->GetStaticFieldID(env,cfgCls,"ARGB_8888","Landroid/graphics/Bitmap$Config;");
 jobject config=(*env)->GetStaticObjectField(env,cfgCls,argb);
 jmethodID create=(*env)->GetStaticMethodID(env,bmpCls,"createBitmap","(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
 jobject bitmap=(*env)->CallStaticObjectMethod(env,bmpCls,create,width,height,config);
 AndroidBitmapInfo info;void *pixels=NULL;
 if(AndroidBitmap_getInfo(env,bitmap,&info)!=ANDROID_BITMAP_RESULT_SUCCESS||AndroidBitmap_lockPixels(env,bitmap,&pixels)!=ANDROID_BITMAP_RESULT_SUCCESS)return bitmap;
 const char*s=(*env)->GetStringUTFChars(env,input,0);Node*root=dom_parse(s?s:"");css_apply(root,width);layout_tree(root,width);uint32_t *packed=(uint32_t*)calloc((size_t)width*height,sizeof(uint32_t));
 if(packed){render_bitmap(root,packed,width,height);
   for(int y=0;y<height;y++)memcpy((uint8_t*)pixels+(size_t)y*info.stride,
        packed+(size_t)y*width,(size_t)width*sizeof(uint32_t));
   free(packed);
 }
 dom_free(root);if(s)(*env)->ReleaseStringUTFChars(env,input,s);AndroidBitmap_unlockPixels(env,bitmap);return bitmap;
}

JNIEXPORT jint JNICALL
Java_id_litebrowser_MainActivity_nativeMeasureHeight(JNIEnv *env,jobject thiz,jstring input,jint width){
 (void)thiz;if(width<1||width>4096)return 1;
 const char*s=(*env)->GetStringUTFChars(env,input,0);
 Node*root=dom_parse(s?s:"");css_apply(root,width);layout_tree(root,width);
 int height=root?root->h:1;
 if(root){for(Node*c=root->first;c;c=c->next){int bottom=c->y+c->h;if(bottom>height)height=bottom;}}
 if(height<1)height=1;if(height>8192)height=8192;
 dom_free(root);if(s)(*env)->ReleaseStringUTFChars(env,input,s);return height;
}
