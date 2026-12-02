// ---------------------------------------------------------------------------
// EXTERNAL backend: рендер и ввод (адаптация Drawing.cpp из reveny).
//  - eglSwapBuffers            → hx::imguiFrame() каждый кадр (без очистки —
//                                рисуем поверх кадра игры)
//  - InputConsumer::initializeMotionEvent → кормим ImGui_ImplAndroid_HandleInputEvent
// ---------------------------------------------------------------------------
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/input.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/mman.h>

#include "Includes/log.h"
#include "Includes/utils.h"
#include "ImGui/backends/imgui_impl_android.h"
#include "libs/dobbyshit.h"
#include "core/backend/app.hpp"

namespace hx { namespace external {

static EGLBoolean (*orig_eglSwapBuffers)(EGLDisplay dpy, EGLSurface surf) = nullptr;
static void (*orig_initializeMotionEvent)(void *event, void *msg) = nullptr;

static EGLBoolean hook_eglSwapBuffers(EGLDisplay dpy, EGLSurface surf) {
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);

    hx::imguiInit();   // идемпотентный; контекст должен существовать ДО input-хуков
    hx::imguiResize(w, h);
    hx::imguiFrame();

    return orig_eglSwapBuffers(dpy, surf);
}

static void hook_initializeMotionEvent(void *event, void *msg) {
    orig_initializeMotionEvent(event, msg);

    // ImGui_ImplAndroid_HandleInputEvent() не имеет guard'а на контекст —
    // до imguiInit() звать нельзя (SEGV по GImGui->IO).
    if (!hx::imguiReady()) return;

    AInputEvent *e = (AInputEvent *) event;
    if (!e || AInputEvent_getType(e) != AINPUT_EVENT_TYPE_MOTION) return;

    ImGui_ImplAndroid_HandleInputEvent(e);
}

void installRenderHooks() {
    // ждём libEGL (рендер-поток игры)
    do {
        sleep(1);
    } while (getAbsoluteAddress("libEGL.so", 0) == 0);

    void *eglSwap = DobbySymbolResolver("libEGL.so", "eglSwapBuffers");
    if (eglSwap) {
        mprotect((void *) (((uintptr_t) eglSwap) & ~(uintptr_t) (getpagesize() - 1)), getpagesize(),
                 PROT_READ | PROT_WRITE | PROT_EXEC);
        DobbyHook(eglSwap, (void *) hook_eglSwapBuffers, (void **) &orig_eglSwapBuffers);
        LOGI("external: eglSwapBuffers hooked");
    } else {
        LOGE("external: eglSwapBuffers not found");
    }

    void *inputFn = DobbySymbolResolver(
        "libinput.so",
        "_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE");
    if (inputFn) {
        mprotect((void *) (((uintptr_t) inputFn) & ~(uintptr_t) (getpagesize() - 1)), getpagesize(),
                 PROT_READ | PROT_WRITE | PROT_EXEC);
        DobbyHook(inputFn, (void *) hook_initializeMotionEvent, (void **) &orig_initializeMotionEvent);
        LOGI("external: InputConsumer::initializeMotionEvent hooked");
    } else {
        LOGE("external: InputConsumer::initializeMotionEvent not found");
    }
}

}} // namespace hx::external
