#include <jni.h>
#include <string.h>
#ifdef LITE_WITH_QUICKJS
#include "quickjs.h"
#endif
JNIEXPORT jboolean JNICALL Java_id_litebrowser_MainActivity_nativeHasJavaScript(JNIEnv *env,jobject thiz) {
    (void)env;(void)thiz;
#ifdef LITE_WITH_QUICKJS
    return JNI_TRUE;
#else
    return JNI_FALSE;
#endif
}
JNIEXPORT jstring JNICALL Java_id_litebrowser_MainActivity_nativeEvaluateJavaScript(JNIEnv *env,jobject thiz,jstring source) {
    (void)thiz;
#ifdef LITE_WITH_QUICKJS
    const char *src=(*env)->GetStringUTFChars(env,source,0);
    JSRuntime *rt=JS_NewRuntime();JSContext *ctx=JS_NewContext(rt);
    JSValue v=JS_Eval(ctx,src,strlen(src),"<page>",JS_EVAL_TYPE_GLOBAL);
    const char *out=JS_ToCString(ctx,v);
    jstring result=(*env)->NewStringUTF(env,out?out:"");
    if(out)JS_FreeCString(ctx,out);JS_FreeValue(ctx,v);JS_FreeContext(ctx);JS_FreeRuntime(rt);
    (*env)->ReleaseStringUTFChars(env,source,src);return result;
#else
    return (*env)->NewStringUTF(env,"JavaScript runtime is not bundled in this build.");
#endif
}
