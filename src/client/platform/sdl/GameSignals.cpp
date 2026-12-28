#ifdef __ANDROID__
#include "client/platform/GameSignals.hpp"
#include <SDL3/SDL.h>
#include <jni.h>

namespace perlin::platform {
    void GameSignals::Update(Phase next) {
        const auto now = std::chrono::steady_clock::now();
        if (phase == next && now < nextPoll)
            return;
        nextPoll = now + std::chrono::seconds(2);
        phase = next;
        reported = false;
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env)
            return;
        if (env->PushLocalFrame(8) < 0) {
            env->ExceptionClear();
            return;
        }
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (activity && !env->ExceptionCheck()) {
            jclass cls = env->GetObjectClass(activity);
            jmethodID update = cls ? env->GetMethodID(cls, "perlinGameUpdate", "(I)[I") : nullptr;
            if (update && !env->ExceptionCheck()) {
                auto data =
                    static_cast<jintArray>(env->CallObjectMethod(activity, update, static_cast<jint>(phase)));
                if (!env->ExceptionCheck() && data && env->GetArrayLength(data) == 5) {
                    jint values[5]{};
                    env->GetIntArrayRegion(data, 0, 5, values);
                    if (!env->ExceptionCheck()) {
                        androidSdk = static_cast<uint32_t>(values[0]);
                        mode = static_cast<uint32_t>(values[1]);
                        reported = values[2] != 0;
                        saver = values[3] != 0;
                        thermal = values[4];
                    }
                }
            }
        }
        if (env->ExceptionCheck())
            env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }
}
#endif
