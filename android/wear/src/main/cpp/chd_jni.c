/*
 * CHD -> raw BIN for the Wear OS ROM inbox: writes the first CD track as 2352-byte sectors,
 * which is what the PS1 ports read. Uses libchdr (BSD-3-Clause, externals/libchdr).
 * Java side: <package>.Chd#convert(String chd, String bin, Object progress) -> 0 on success,
 * negative error code otherwise. progress.update(int) is called with 0..100.
 * The Java class is set at compile time with CHD_JAVA_CLASS ("com/foo/Chd").
 */
#include <jni.h>
#include "chd_convert.h"

#ifndef CHD_JAVA_CLASS
#error "define CHD_JAVA_CLASS"
#endif

typedef struct { JNIEnv *env; jobject progress; jmethodID update; } Reporter;

static void report(void *context, int percent) {
    Reporter *r = (Reporter *) context;
    (*r->env)->CallVoidMethod(r->env, r->progress, r->update, percent);
    if ((*r->env)->ExceptionCheck(r->env)) (*r->env)->ExceptionClear(r->env);
}

static jint convert(JNIEnv *env, jclass cls, jstring jin, jstring jout, jobject progress) {
    (void) cls;
    const char *in = (*env)->GetStringUTFChars(env, jin, NULL);
    const char *out = (*env)->GetStringUTFChars(env, jout, NULL);
    jmethodID update = NULL;
    if (progress) {
        jclass pc = (*env)->GetObjectClass(env, progress);
        update = (*env)->GetMethodID(env, pc, "update", "(I)V");
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); update = NULL; }
    }
    Reporter reporter = {env, progress, update};
    const int rc = chd_to_bin(in, out, update ? report : NULL, &reporter);
    (*env)->ReleaseStringUTFChars(env, jin, in);
    (*env)->ReleaseStringUTFChars(env, jout, out);
    return rc;
}

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void) reserved;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **) &env, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass c = (*env)->FindClass(env, CHD_JAVA_CLASS);
    if (!c) return JNI_ERR;
    static const JNINativeMethod m[] = {
        {"convert", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Object;)I", (void *) convert},
    };
    if ((*env)->RegisterNatives(env, c, m, 1) != 0) return JNI_ERR;
    return JNI_VERSION_1_6;
}
