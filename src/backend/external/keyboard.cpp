// ---------------------------------------------------------------------------
// EXTERNAL backend: экранная клавиатура для ImGui_InputTextAndroid.
// Рендер в external идёт через EGL-хук, поэтому из Dex-моста нужен только
// Java-класс NativeKeyboard — грузим тот же встроенный dex (classesdex.h),
// что и internal, но без ImGuiManager/RegisterNatives/Init.
// ---------------------------------------------------------------------------
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <string>
#include <vector>

#include "Includes/log.h"
#include "Includes/utils.h"
#include "Includes/classesdex.h"

// extern-глобалы из utils.h: в external их никто не определяет (internal
// определяет их у себя в bootstrap.cpp), так что делаем это здесь.
JavaVM* JNI_VM = nullptr;
jclass com_id9909_ImGuiManager = nullptr;
jclass com_id9909_NativeKeyboard = nullptr;
std::vector<std::string> JNI_MAPPING;

static void* keyboard_initthread(void*) {
    LOGI("keyboard: init thread start");
    JNIEnv* env = nullptr;
    hack_art_init(&env);
    if (!JNI_VM || !env) return nullptr;

    jobject context = nullptr;
    for (int i = 0; i < 10001 && !context; i++) {
        usleep(10000);
        context = getCurrentActivity(env);
    }
    if (!context) { LOGE("keyboard: no activity"); return nullptr; }
    env->DeleteLocalRef(context);

    jobject classLoader = LoadDEX(env, com_id9909_dex, com_id9909_dex_len, true);
    if (!classLoader) { LOGE("keyboard: LoadDEX failed"); return nullptr; }

    jclass mappingManager = ClassLoader_GetClass(env, classLoader, "a");
    if (!mappingManager) { LOGE("keyboard: mapping class missing"); return nullptr; }
    jmethodID getMapping = env->GetStaticMethodID(mappingManager, "get", "()[Ljava/lang/String;");
    if (!getMapping) return nullptr;
    jobjectArray arr = (jobjectArray) env->CallStaticObjectMethod(mappingManager, getMapping);
    if (!arr) { LOGE("keyboard: mapping empty"); return nullptr; }
    JNI_MAPPING = jsa2vstd(env, arr);
    env->DeleteLocalRef(arr);
    env->DeleteGlobalRef(mappingManager);

    if (JNI_MAPPING.size() <= JNIMAPPING_NATIVEKEYBOARD) {
        LOGE("keyboard: mapping too small (%zu)", JNI_MAPPING.size());
        return nullptr;
    }
    com_id9909_NativeKeyboard = ClassLoader_GetClass(env, classLoader, JNI_MAPPING[JNIMAPPING_NATIVEKEYBOARD]);
    if (!com_id9909_NativeKeyboard) { LOGE("keyboard: NativeKeyboard class missing"); return nullptr; }

    g_nativeKeyboardAvailable = true;
    LOGI("keyboard: NativeKeyboard ready");
    return nullptr;
}

namespace hx { namespace external {
void startKeyboardInit() {
    pthread_t tid;
    pthread_create(&tid, nullptr, keyboard_initthread, nullptr);
    pthread_detach(tid);
}
}} // namespace hx::external
