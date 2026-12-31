#include <jni.h>
JNIEXPORT jint JNICALL Java_id_litebrowser_MainActivity_nativeCopyBitmapPixels(JNIEnv *env,
                                                                               jobject thiz,
                                                                               jobject bitmap,
                                                                               jintArray output) {
    (void)thiz;
    if (!bitmap || !output)
        return 0;
    jclass cls = (*env)->GetObjectClass(env, bitmap);
    jmethodID getW = (*env)->GetMethodID(env, cls, "getWidth", "()I");
    jmethodID getH = (*env)->GetMethodID(env, cls, "getHeight", "()I");
    jint w = (*env)->CallIntMethod(env, bitmap, getW), h = (*env)->CallIntMethod(env, bitmap, getH);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096)
        return 0;
    if ((*env)->GetArrayLength(env, output) < w * h)
        return 0;
    jclass bmp = (*env)->FindClass(env, "android/graphics/Bitmap");
    jmethodID getPixels = (*env)->GetMethodID(env, bmp, "getPixels", "([IIIIIII)V");
    (*env)->CallVoidMethod(env, bitmap, getPixels, output, 0, w, 0, 0, w, h);
    return w * h;
}
