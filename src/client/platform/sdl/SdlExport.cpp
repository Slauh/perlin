#include "client/platform/sdl/SdlAppPlatform.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#elif defined(PERLIN_IOS)
#include "client/platform/ios/ExportMedia.hpp"
#endif

#if defined(__ANDROID__)
namespace {
    // Calls `boolean name(String text, int number)` of the activity.
    bool CallActivity(const char* name, const std::string& text, int number = 0) {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env || env->PushLocalFrame(8) < 0) {
            if (env)
                env->ExceptionClear();
            return false;
        }
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        jclass type = activity ? env->GetObjectClass(activity) : nullptr;
        jmethodID method = type ? env->GetMethodID(type, name, "(Ljava/lang/String;I)Z") : nullptr;
        jstring argument = method ? env->NewStringUTF(text.c_str()) : nullptr;
        const bool result =
            argument && env->CallBooleanMethod(activity, method, argument, number) == JNI_TRUE;
        const bool failed = env->ExceptionCheck();
        if (failed)
            env->ExceptionClear();
        env->PopLocalFrame(nullptr);
        return result && !failed;
    }
}
#endif

void AppPlatform_SDL::ShowExportProgress(const std::string& text, float fraction) {
    if (args.hidden || args.headless)
        return;
    const int permille = static_cast<int>(std::lround(std::clamp(fraction, 0.0f, 1.0f) * 1000));
#if defined(__ANDROID__)
    CallActivity("showExportProgress", text, permille);
#elif defined(PERLIN_IOS)
    perlin::ios::ShowExportProgress(text, static_cast<float>(permille) / 1000);
#else
    exportWindow.Show(text, static_cast<float>(permille) / 1000);
#endif
}

bool AppPlatform_SDL::TakeExportCancel() {
#if defined(__ANDROID__)
    return CallActivity("takeExportCancel", {});
#elif defined(PERLIN_IOS)
    return perlin::ios::TakeExportCancel();
#else
    return exportWindow.TakeCancel();
#endif
}

bool AppPlatform_SDL::PublishMedia(const std::string& path) {
#if defined(__ANDROID__)
    return CallActivity("publishMedia", path);
#elif defined(PERLIN_IOS)
    return perlin::ios::PublishMedia(path);
#else
    (void)path;
    return false;
#endif
}

void AppPlatform_SDL::ShowMedia(const std::string& path) {
#if defined(__ANDROID__)
    CallActivity("showMedia", path);
#elif defined(PERLIN_IOS)
    perlin::ios::ShowPhotos();
#else
    (void)path;
#endif
}
