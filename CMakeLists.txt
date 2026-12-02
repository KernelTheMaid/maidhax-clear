cmake_minimum_required(VERSION 3.22.1)

set(LOCAL_PATH ${CMAKE_CURRENT_SOURCE_DIR})
set(MODULE_NAME maidhax)

# ---------------------------------------------------------------------------
# Бекенд: internal (.so-библиотека) | external (zygisk-модуль).
# Общий код (src/core, src/modules, src/ui, ...) собирается в оба.
#   cmake -DMAIDHAX_BACKEND=internal|external
# ---------------------------------------------------------------------------
set(MAIDHAX_BACKEND "internal" CACHE STRING "internal | external")

project(${MODULE_NAME})

set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_ANDROID_API 26)
set(CMAKE_SYSTEM_VERSION 26)
set(CMAKE_ANDROID_STL_TYPE c++_static)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Quirrel
set(SQ64 ON CACHE BOOL "" FORCE)          # 64-битные integer
set(SQUSEDOUBLE ON CACHE BOOL "" FORCE)   # double вместо float (опционально)
add_subdirectory(${LOCAL_PATH}/libs/quirrel ${CMAKE_BINARY_DIR}/quirrel)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type" FORCE)
endif()

# --- ImGui ---
file(GLOB IMGUI_SRC
        "${LOCAL_PATH}/ImGui/*.c"
        "${LOCAL_PATH}/ImGui/*.cpp"
)

# --- KittyMemory ---
file(GLOB KITTYMEMORY_SRC
        "${LOCAL_PATH}/Includes/KittyMemory/*.c"
        "${LOCAL_PATH}/Includes/KittyMemory/*.cpp"
)

# --- Keystone ---
add_library(libkeystone STATIC IMPORTED)
set_target_properties(libkeystone PROPERTIES
        IMPORTED_LOCATION
        "${LOCAL_PATH}/Includes/KittyMemory/Deps/Keystone/libs-android/${ANDROID_ABI}/libkeystone.a"
)

# --- Dobby ---
add_library(dobby STATIC IMPORTED)
set_target_properties(dobby PROPERTIES
        IMPORTED_LOCATION "${LOCAL_PATH}/libs/libdobby.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LOCAL_PATH}/libs"
)

# --- OpenSSL ---
add_library(ssl STATIC IMPORTED)
set_target_properties(ssl PROPERTIES
        IMPORTED_LOCATION "${LOCAL_PATH}/libs/openssl/lib/${ANDROID_ABI}/libssl.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LOCAL_PATH}/libs/openssl/include"
)

add_library(crypto STATIC IMPORTED)
set_target_properties(crypto PROPERTIES
        IMPORTED_LOCATION "${LOCAL_PATH}/libs/openssl/lib/${ANDROID_ABI}/libcrypto.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LOCAL_PATH}/libs/openssl/include"
)

# --- curl ---
add_library(curl STATIC IMPORTED)
set_target_properties(curl PROPERTIES
        IMPORTED_LOCATION "${LOCAL_PATH}/libs/curl/lib/${ANDROID_ABI}/libcurl.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LOCAL_PATH}/libs/curl/include"
        INTERFACE_COMPILE_DEFINITIONS "CURL_STATICLIB"
        INTERFACE_LINK_LIBRARIES "ssl;crypto;z"
)

# --- source lists ---
set(CORE_SRC
        src/core/hooks/hook.cpp
        src/core/hooks/hook_registry.cpp
        src/core/module_registry.cpp
        src/core/module_manager.cpp
)
set(NET_SRC
        src/net/http_client.cpp
        src/net/firebase_client.cpp
)
set(ACCOUNT_SRC
        src/account/account.cpp
        src/hwid/hwid.cpp
        src/ui/texture_loader.cpp
)
set(UI_SRC
        src/ui/menu_registry.cpp
        src/ui/menus/eternity_menu.cpp
        src/ui/notifications/notification_manager.cpp
        src/ui/themes/default.cpp
        src/ui/config/value_capture.cpp
        src/ui/config/config_manager.cpp
        src/ui/sound/sound_manager.cpp
)
set(SCRIPT_SRC
        src/script/script_engine.cpp
        src/script/api.cpp
)
set(MODULE_SRC
        src/modules/misc/god.cpp
        src/modules/misc/antiKick.cpp
        src/modules/misc/ownerGet.cpp
        src/modules/misc/playerCount.cpp
        src/modules/misc/nameHook.cpp
        src/modules/misc/esp.cpp
        src/modules/misc/watermark.cpp
        src/modules/misc/chams.cpp
        src/modules/misc/orbit.cpp
        src/modules/misc/soundboard.cpp
        src/modules/misc/speed.cpp
        src/modules/misc/ScriptingModule.cpp
        src/modules/misc/healthAdder.cpp
        src/modules/misc/playerSelect.cpp
        src/modules/misc/zombieSpawner.cpp
        src/modules/misc/chatSender.cpp
        src/modules/misc/chatBypass.cpp
        src/modules/misc/sceneExplorer.cpp
        src/modules/misc/objLoader.cpp
        src/modules/misc/runtimeObjSpawner.cpp
        src/modules/misc/glbLoader.cpp
        src/modules/misc/playerKicker.cpp
        src/modules/misc/chatImageSender.cpp
        src/modules/misc/flight.cpp
        src/modules/misc/heliHeight.cpp
        src/modules/misc/tamagotchi.cpp
)
set(HOOKS_SRC
        src/hooks/libc/open.cpp
)

# --- backend: внутренний (JNI/Dex) или внешний (Zygisk + EGL) ---
if(MAIDHAX_BACKEND STREQUAL "external")
    set(BACKEND_SRC
            src/backend/external/zygisk_main.cpp
            src/backend/external/render_hooks.cpp
            src/backend/external/keyboard.cpp
    )
    set(BACKEND_DEFINES MAIDHAX_BACKEND_EXTERNAL=1)
else()
    set(BACKEND_SRC
            src/backend/internal/bootstrap.cpp
    )
    set(BACKEND_DEFINES MAIDHAX_BACKEND_INTERNAL=1)
endif()

set(COMMON_SRC
        src/core/backend/app.cpp
        src/mod_main.cpp
)

# --- target ---
add_library(${MODULE_NAME} SHARED
        ${COMMON_SRC}
        ${BACKEND_SRC}
        stb_image_impl.cpp
        ${CORE_SRC}
        ${NET_SRC}
        ${ACCOUNT_SRC}
        ${UI_SRC}
        ${MODULE_SRC}
        ${SCRIPT_SRC}
        ${HOOKS_SRC}
        ${IMGUI_SRC}
        ImGui/backends/imgui_impl_android.cpp
        ImGui/backends/imgui_impl_opengl3.cpp
        ${KITTYMEMORY_SRC}
)

set(OPTIMIZ_FLAGS
        -Oz
        -flto
        -fPIC
        -fvisibility=hidden
        -fvisibility-inlines-hidden
)

target_include_directories(${MODULE_NAME} PRIVATE
        ${LOCAL_PATH}
        ${LOCAL_PATH}/src
        ${LOCAL_PATH}/ImGui
        ${LOCAL_PATH}/Includes
        ${LOCAL_PATH}/libs
        ${LOCAL_PATH}/libs/nlohmann
        ${LOCAL_PATH}/libs/openssl/include
        ${LOCAL_PATH}/libs/stb              
        ${LOCAL_PATH}/libs/quirrel/sqrat/include
        ${LOCAL_PATH}/libs/quirrel/include
        ${LOCAL_PATH}/libs/quirrel/sqstdlib
        ${LOCAL_PATH}/libs/quirrel/sqmodules
)

target_compile_definitions(${MODULE_NAME} PRIVATE
        NDEBUG
        _FORTIFY_SOURCE=2
        ${BACKEND_DEFINES}
)

target_compile_options(${MODULE_NAME} PRIVATE
        ${ARCH_CFLAGS}
        ${OPTIMIZ_FLAGS}
        -g0
        -ffunction-sections
        -fdata-sections
        -fstack-protector-strong
        -frtti
        -fno-exceptions
        -fno-ident
        -fno-asynchronous-unwind-tables
        -fno-unwind-tables
        -fomit-frame-pointer
        -fmerge-all-constants
        -fno-strict-aliasing
        -fno-math-errno
        -w
)

target_link_options(${MODULE_NAME} PRIVATE
        ${ARCH_CFLAGS}
        ${OPTIMIZ_FLAGS}
        -g0
        -Wl,--gc-sections
        -Wl,--strip-debug
        -Wl,--strip-all
        -Wl,--exclude-libs,ALL
        -Wl,--icf=safe
        -Wl,--hash-style=gnu
        -Wl,--build-id=none
        -Wl,-z,relro
        -Wl,-z,now
        -Wl,-z,noexecstack
        -pthread
)

target_link_libraries(${MODULE_NAME}
        OpenSLES
        dobby
        curl
        crypto
        libkeystone
        log
        android
        EGL
        GLESv2
        GLESv3
        GLESv1_CM
        z
        squirrel
        sqstdlib
        sqmodules          # для работы с модулями (sqModules.h)
        quirrel-compiler
)
