#ifndef ANDROIDHELPERS_H
#define ANDROIDHELPERS_H
// god i need to sort these out soon
#include <string>
#include <jni.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/window.h>
#include <pthread.h>
#include <paddleboat/paddleboat.h>

#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <swappy/swappyGL.h>
#include <swappy/swappyGL_extra.h>

struct JNISetup {
    jclass clazz; // activity class
    jobject thiz; // activity object
    JNIEnv *env;  // jni env
};
struct JNISetup *GetJNISetup();

typedef struct android_app android_app;
extern android_app *app;
extern jmethodID getFD;
extern jmethodID writeLog;

extern jmethodID showLoading;
extern jmethodID hideLoading;
extern jmethodID setLoading;
extern jmethodID setPixSize;

class GameActivity;
class GameActivityKeyEvent;

#ifdef RETRO_JNI_PREFIX
// sonicmania-mobile: the JNI functions belong to the Java class set at build time (CMake RETRO_ANDROID_JNI_CLASS, mangled
// into RETRO_JNI_PREFIX = Java_<package>_<class>); all of them are on that one class
#define RETRO_JNI_CAT2(prefix, name) prefix##_##name
#define RETRO_JNI_CAT(prefix, name)  RETRO_JNI_CAT2(prefix, name)
#define jniname(name, class)          RETRO_JNI_CAT(RETRO_JNI_PREFIX, name)
#else
#define jniname(name, class) Java_org_rems_rsdkv5_##class##_##name
#endif
#define jnifunc(name, class, ...) jniname(name, class)(JNIEnv *env, jclass cls, __VA_ARGS__)
#define jnifuncN(name, class) jniname(name, class)(JNIEnv *env, jclass cls)

extern "C" JNIEXPORT void JNICALL jnifunc(nativeOnTouch, RSDK, jint finger, jint action, jfloat x, jfloat y);
extern "C" JNIEXPORT jbyteArray JNICALL jnifunc(nativeLoadFile, RSDK, jstring file);
extern "C" JNIEXPORT void JNICALL jnifunc(nativeSetTouchPad, RSDK, jint mask);
extern "C" JNIEXPORT void JNICALL jnifunc(nativeSetMenuScreen, RSDK, jint w, jint h);
extern "C" JNIEXPORT jint JNICALL jnifuncN(nativeMenuActive, RSDK);
extern "C" JNIEXPORT jboolean JNICALL jnifuncN(nativeInLevel, RSDK);

void AndroidCommandCallback(android_app *app, int32 cmd);
bool AndroidKeyDownCallback(GameActivity *activity, const GameActivityKeyEvent *event);
bool AndroidKeyUpCallback(GameActivity *activity, const GameActivityKeyEvent *event);

void ShowLoadingIcon();
void HideLoadingIcon();
void SetLoadingIcon();

void AndroidModEvent(const char *folder, const char *problem);
// is there an Android library for this LogicFile? (the same places as ModStore.library)
bool AndroidModHasLibrary(const std::string &modDir, std::string logic);
#endif // ANDROID_ANDROIDHELPERS_H
