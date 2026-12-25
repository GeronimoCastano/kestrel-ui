/* Windows, Linux and Android. power.m has macOS and iOS. */
#include "power.h"

#if defined(_WIN32)
#include <windows.h>

int power_level(void) {
    SYSTEM_POWER_STATUS now;
    if (!GetSystemPowerStatus(&now) || now.BatteryLifePercent > 100) return -1;
    return now.BatteryLifePercent;
}

#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>

/* power.java has the class Power. */
int power_level(void) {
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject activity = SDL_GetAndroidActivity();
    jclass power = (*env)->FindClass(env, "Power");
    jmethodID level = (*env)->GetStaticMethodID(env, power, "level", "(Landroid/content/Context;)I");
    int found = (*env)->CallStaticIntMethod(env, power, level, activity);
    (*env)->DeleteLocalRef(env, power);
    (*env)->DeleteLocalRef(env, activity);
    return found;
}

#elif defined(__linux__)
#include <stdio.h>

int power_level(void) {
    int level = -1;
    FILE *file = fopen("/sys/class/power_supply/BAT0/capacity", "r");
    if (file == NULL) return -1;
    if (fscanf(file, "%d", &level) != 1) level = -1;
    fclose(file);
    return level;
}
#endif
