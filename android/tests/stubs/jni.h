/* Minimal JNI header stub for standalone host compilation of kirby_android_bridge.c */
#ifndef KIRBY_ANDROID_TEST_JNI_H
#define KIRBY_ANDROID_TEST_JNI_H

#include <stdint.h>
#include <stddef.h>

#define JNIEXPORT
#define JNICALL
#define JNI_FALSE 0
#define JNI_TRUE  1

typedef uint8_t  jboolean;
typedef int32_t  jint;
typedef void    *jclass;
typedef void    *jstring;

struct JNINativeInterface_;
typedef const struct JNINativeInterface_ *JNIEnv;

struct JNINativeInterface_ {
    const char *(*GetStringUTFChars)(JNIEnv *env, jstring str, jboolean *isCopy);
    void (*ReleaseStringUTFChars)(JNIEnv *env, jstring str, const char *chars);
    jstring (*NewStringUTF)(JNIEnv *env, const char *utf);
};

#endif /* KIRBY_ANDROID_TEST_JNI_H */
