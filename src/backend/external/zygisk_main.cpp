// ---------------------------------------------------------------------------
// EXTERNAL backend: вход через Zygisk (база — reveny/Zygisk-ImGui-Mod-Menu).
// Модуль загружается Zygisk'ом в процесс игры, рендер — через EGL-хук,
// ввод — через хук InputConsumer. Общая логика — в core/backend/app.cpp.
// ---------------------------------------------------------------------------
#include <jni.h>
#include <pthread.h>
#include <string>
#include <thread>

#include "Includes/zygisk.hpp"
#include "Includes/log.h"
#include "core/backend/app.hpp"

#define TARGET_PACKAGE "com.catsbit.sandbox3d"

namespace hx { namespace external {
void installRenderHooks(); // render_hooks.cpp
void startKeyboardInit();  // keyboard.cpp — Dex-мост NativeKeyboard для InputText
}} // namespace hx::external

using zygisk::Api;
using zygisk::AppSpecializeArgs;
using zygisk::ServerSpecializeArgs;

static void external_boot() {
    hx::setBackendName("external");
    hx::bootCore();
    hx::detail::runMain();
    hx::external::startKeyboardInit();
    hx::external::installRenderHooks();
    hx::startThreads();
}

class MaidhaxZygisk : public zygisk::ModuleBase {
public:
    void onLoad(Api *_api, JNIEnv *_env) override {
        this->api = _api;
        this->env = _env;
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        auto packageName = env->GetStringUTFChars(args->nice_name, nullptr);
        preSpecialize(packageName);
        env->ReleaseStringUTFChars(args->nice_name, packageName);
    }

    void postAppSpecialize(const AppSpecializeArgs *) override {
        if (!enableHack) {
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        std::thread([] { external_boot(); }).detach();
    }

private:
    Api *api{};
    JNIEnv *env{};
    bool enableHack{};

    void preSpecialize(const char *packageName) {
        if (std::string(packageName) != TARGET_PACKAGE) {
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        LOGI("zygisk: detect game: %s", packageName);
        enableHack = true;
    }
};

REGISTER_ZYGISK_MODULE(MaidhaxZygisk)
