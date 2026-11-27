/*
 * CHD -> raw BIN for the Wear OS ROM inbox: writes the first CD track as 2352-byte sectors,
 * which is what the PS1 ports read. Uses libchdr (BSD-3-Clause, externals/libchdr).
 * Java side: <package>.Chd#convert(String chd, String bin, Object progress) -> 0 on success,
 * negative error code otherwise. progress.update(int) is called with 0..100.
 * The Java class is set at compile time with CHD_JAVA_CLASS ("com/foo/Chd").
 */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libchdr/chd.h>

#ifndef CHD_JAVA_CLASS
#error "define CHD_JAVA_CLASS"
#endif

#define CD_FRAME 2352
#define CD_TAG_V2 0x43485432 /* 'CHT2' */
#define CD_TAG_V1 0x43485452 /* 'CHTR' */

enum { E_OPEN = -1, E_NOTCD = -2, E_COOKED = -3, E_OUT = -4, E_READ = -5, E_WRITE = -6 };

static int first_track(chd_file *chd, int *frames, char *type, size_t typelen) {
    char meta[256];
    uint32_t len = 0, tag = 0;
    uint8_t flags = 0;
    int track = 0;
    if (chd_get_metadata(chd, CD_TAG_V2, 0, meta, sizeof(meta) - 1, &len, &tag, &flags) == CHDERR_NONE ||
        chd_get_metadata(chd, CD_TAG_V1, 0, meta, sizeof(meta) - 1, &len, &tag, &flags) == CHDERR_NONE) {
        meta[len < sizeof(meta) ? len : sizeof(meta) - 1] = 0;
        char t[32] = {0};
        if (sscanf(meta, "TRACK:%d TYPE:%31s", &track, t) == 2) {
            const char *f = strstr(meta, "FRAMES:");
            if (!f) return 0;
            *frames = atoi(f + 7);
            strncpy(type, t, typelen - 1);
            type[typelen - 1] = 0;
            return 1;
        }
    }
    return 0;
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

    chd_file *chd = NULL;
    FILE *fo = NULL;
    uint8_t *hunk = NULL;
    int rc = 0;

    if (chd_open(in, CHD_OPEN_READ, NULL, &chd) != CHDERR_NONE) { rc = E_OPEN; goto done; }
    const chd_header *h = chd_get_header(chd);
    int frames = 0;
    char type[32];
    if (!h || h->unitbytes < CD_FRAME || !first_track(chd, &frames, type, sizeof(type)) || frames <= 0) {
        rc = E_NOTCD;
        goto done;
    }
    if (strstr(type, "_RAW") == NULL) { rc = E_COOKED; goto done; }  /* MODE1/MODE2_FORM1: no raw sectors */

    fo = fopen(out, "wb");
    if (!fo) { rc = E_OUT; goto done; }
    hunk = (uint8_t *) malloc(h->hunkbytes);
    if (!hunk) { rc = E_READ; goto done; }

    uint32_t per_hunk = h->hunkbytes / h->unitbytes;
    int written = 0, last = -1;
    for (uint32_t i = 0; i < h->totalhunks && written < frames; i++) {
        if (chd_read(chd, i, hunk) != CHDERR_NONE) { rc = E_READ; goto done; }
        for (uint32_t f = 0; f < per_hunk && written < frames; f++, written++) {
            if (fwrite(hunk + (size_t) f * h->unitbytes, 1, CD_FRAME, fo) != CD_FRAME) { rc = E_WRITE; goto done; }
        }
        int pct = (int) ((long long) written * 100 / frames);
        if (update && pct != last) {
            last = pct;
            (*env)->CallVoidMethod(env, progress, update, pct);
            if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        }
    }
    if (written < frames) rc = E_READ;

done:
    if (fo) {
        if (fclose(fo) != 0 && rc == 0) rc = E_WRITE;
        if (rc != 0) remove(out);
    }
    free(hunk);
    if (chd) chd_close(chd);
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
