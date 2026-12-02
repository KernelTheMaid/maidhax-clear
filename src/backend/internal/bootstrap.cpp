// ---------------------------------------------------------------------------
// INTERNAL backend bootstrap.
// Загружается как .so внутрь игры: JNI/Dex-мост (ImGuiManager), Java-driven
// рендер/ввод. Вся общая логика — в core/backend/app.cpp (namespace hx).
// ---------------------------------------------------------------------------
#include <jni.h>
#include <pthread.h>
#include <curl/curl.h>
#include <cstring>
#include <vector>
#include <string>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include "Includes/log.h"
#include "Includes/utils.h"
#include "Includes/classesdex.h"
#include "account/account.hpp"
#include "script/script_engine.hpp"
#include "core/hooks/hook_registry.hpp"
#include "core/backend/app.hpp"

using namespace std;

inline JavaVM* JNI_VM = nullptr;
inline jclass com_id9909_ImGuiManager = nullptr;
inline jclass com_id9909_NativeKeyboard = nullptr;
inline vector<string> JNI_MAPPING = {};

// --- JNI bridge: Java ImGuiManager → общий hx-слой ---------------------------
void com_id9909_ImGuiManager_init(JNIEnv*, jclass) {
    hx::imguiInit();
}

void com_id9909_ImGuiManager_render(JNIEnv*, jclass) {
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    hx::imguiFrame();
}

void com_id9909_ImGuiManager_resize(JNIEnv*, jclass, jint w, jint h) {
    hx::imguiResize(w, h);
}

jboolean com_id9909_ImGuiManager_click(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    return hx::feedTouch(action, x, y) ? JNI_TRUE : JNI_FALSE;
}

void com_id9909_LuaRunnable_nativeRun(JNIEnv*, jclass, jint) {}

void com_id9909_LuaProxy_nativeInvoke(JNIEnv*, jclass, jint) {}

void com_id9909_LuaProxy_nativeDestroy(JNIEnv*, jclass, jint) {}

// --- Dex loading: ImGuiManager bridge ----------------------------------------
// (hack_art_init теперь общий — в Includes/utils.h)
void* imgui_initthread(void* p0) {
    LOGD("imgui_initthread");
    JNIEnv* env = nullptr;
    jobject com_id9909 = nullptr;
    hack_art_init(&env);
    if (!JNI_VM || !env) return NULL;
    LOGD("JavaVM && JNIEnv not null");
    *(bool*) p0 = true;
    jobject context = nullptr;
    for (int i = 0; i < 10001 && !context; i++) {
        usleep(10000);
        context = getCurrentActivity(env);
    }
    if (!context) return NULL;
    LOGD("Context not null");
    com_id9909 = LoadDEX(env, com_id9909_dex, com_id9909_dex_len, true);
    if (!com_id9909) return NULL;
    LOGD("Dex loaded");
    jclass mappingManager = ClassLoader_GetClass(env, com_id9909, "a");
    if (!mappingManager) return NULL;
    jmethodID getMapping = env->GetStaticMethodID(mappingManager, "get", "()[Ljava/lang/String;");
    if (!getMapping) return NULL;
    jobjectArray arr = (jobjectArray) env->CallStaticObjectMethod(mappingManager, getMapping);
    if (!arr) return NULL;
    JNI_MAPPING = jsa2vstd(env, arr);
    com_id9909_ImGuiManager = ClassLoader_GetClass(env, com_id9909, JNI_MAPPING[JNIMAPPING_IMGUIMANAGER]);
    if (!com_id9909_ImGuiManager) return NULL;
    com_id9909_NativeKeyboard = ClassLoader_GetClass(env, com_id9909, JNI_MAPPING[JNIMAPPING_NATIVEKEYBOARD]);
    if (!com_id9909_NativeKeyboard) return NULL;
    env->DeleteGlobalRef(mappingManager);
    env->DeleteLocalRef(arr);
    LOGD("Classes loaded");
    const JNINativeMethod bridgeMethods[] = {
            {JNI_MAPPING[JNIMAPPING_IMGUIMANAGER_BRIDGE_INIT].c_str(),   "()V",    (void*)com_id9909_ImGuiManager_init},
            {JNI_MAPPING[JNIMAPPING_IMGUIMANAGER_BRIDGE_RENDER].c_str(), "()V",    (void*)com_id9909_ImGuiManager_render},
            {JNI_MAPPING[JNIMAPPING_IMGUIMANAGER_BRIDGE_RESIZE].c_str(), "(II)V",  (void*)com_id9909_ImGuiManager_resize},
            {JNI_MAPPING[JNIMAPPING_IMGUIMANAGER_BRIDGE_CLICK].c_str(),  "(IFF)Z", (void*)com_id9909_ImGuiManager_click},
    };
    if (env->RegisterNatives(com_id9909_ImGuiManager, bridgeMethods, 4) != JNI_OK) return NULL;
    LOGD("Natives registered");
    jmethodID initMethod = env->GetStaticMethodID(com_id9909_ImGuiManager, JNI_MAPPING[JNIMAPPING_IMGUIMANAGER_INIT].c_str(), "(Landroid/app/Activity;)V");
    if (!initMethod) return NULL;
    env->CallStaticVoidMethod(com_id9909_ImGuiManager, initMethod, context);
    LOGI("ImGuiManager Init done");
    env->DeleteLocalRef(context);

    // NativeKeyboard (скрин-клавиатура) доступен только в internal бекенде
    g_nativeKeyboardAvailable = true;

    LOGD("imgui_initthread done");
    return NULL;
}

// --- lifecycle ---------------------------------------------------------------
__attribute__((constructor))
void lib_constructor() {
    hx::setBackendName("internal");
    hx::bootCore();
    hx::detail::runMain();

    static bool done = false;
    pthread_t init_tid;
    pthread_create(&init_tid, NULL, imgui_initthread, (void*)&done);
    while (!done) usleep(10000);

    hx::startThreads();
}

__attribute__((destructor))
static void on_lib_unload() {
    account::shutdown();
    script::shutdown();
    HookRegistry::get().uninstallAll();
    curl_global_cleanup();
}
