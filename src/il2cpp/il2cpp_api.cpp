#include "il2cpp/il2cpp_api.hpp"

#include "libs/dobbyshit.h"
#include "Includes/log.h"

// ---------------------------------------------------------------------------
// ===== Определения il2cpp-api (extern в заголовке) =====
// ---------------------------------------------------------------------------
void* (*il2cpp_domain_get)() = nullptr;
void* (*il2cpp_domain_assembly_open)(void* domain, const char* name) = nullptr;
void* (*il2cpp_assembly_get_image)(void* assembly) = nullptr;
void* (*il2cpp_class_from_name)(void* image, const char* ns, const char* name) = nullptr;
void* (*il2cpp_class_get_method_from_name)(void* klass, const char* name, int argc) = nullptr;
void* (*il2cpp_array_new)(void* elementClass, size_t length) = nullptr;
void* (*il2cpp_value_box)(void* klass, void* data) = nullptr;
void* (*il2cpp_runtime_invoke)(void* method, void* obj, void** params, void** exc) = nullptr;
void* (*il2cpp_get_corlib)() = nullptr;
void* (*il2cpp_thread_attach)(void* domain) = nullptr;
void* (*il2cpp_object_unbox)(void* obj) = nullptr;
void* (*il2cpp_class_get_type)(void* klass) = nullptr;
void* (*il2cpp_type_get_object)(const void* type) = nullptr;
void* (*il2cpp_class_get_fields)(void* klass, void** iter) = nullptr;
int32_t (*il2cpp_field_get_offset)(void* field) = nullptr;
const void** (*il2cpp_domain_get_assemblies)(void* domain, size_t* size) = nullptr;
void*        (*il2cpp_string_new)(const char* str) = nullptr;
const char* (*il2cpp_class_get_name)(void* klass) = nullptr;
const char* (*il2cpp_field_get_name)(void* field) = nullptr;
void  (*il2cpp_field_get_value)(void* obj, void* field, void* value) = nullptr;
void  (*il2cpp_field_set_value)(void* obj, void* field, void* value) = nullptr;
void* (*il2cpp_field_get_type)(void* field) = nullptr;
void* (*il2cpp_object_new)(void* klass) = nullptr;
void* (*il2cpp_class_get_methods)(void* klass, void** iter) = nullptr;
const char* (*il2cpp_method_get_name)(void* method) = nullptr;
uint32_t (*il2cpp_method_get_param_count)(void* method) = nullptr;
void* (*il2cpp_method_get_param)(void* method, uint32_t index) = nullptr;
const char* (*il2cpp_type_get_name)(const void* type) = nullptr;
void  (*il2cpp_free)(void* ptr) = nullptr;

// ---------------------------------------------------------------------------
// ===== Утилиты =====
// ---------------------------------------------------------------------------
std::vector<void*> ArrayToVector(void* array) {
    std::vector<void*> result;
    if (!array) return result;
    uintptr_t base = reinterpret_cast<uintptr_t>(array);
    uint32_t length = *reinterpret_cast<uint32_t*>(base + kArrayLengthOffset);
    if (length == 0 || length > 0x100000) return result;
    void** items = reinterpret_cast<void**>(base + kArrayFirstItemOffset);
    result.reserve(length);
    for (uint32_t i = 0; i < length; ++i) result.push_back(items[i]);
    return result;
}

std::string Il2CppStringToUtf8(void* il2cppString) {
    if (!il2cppString) return {};
    uintptr_t base = reinterpret_cast<uintptr_t>(il2cppString);
    int32_t len = *reinterpret_cast<int32_t*>(base + kStringLengthOffset);
    if (len <= 0 || len > 0x100000) return {};
    const uint16_t* chars = reinterpret_cast<const uint16_t*>(base + kStringCharsOffset);
    std::string out; out.reserve(len);
    for (int32_t i = 0; i < len; ++i) {
        uint32_t c = chars[i];
        if (c < 0x80) out.push_back((char)c);
        else if (c < 0x800) {
            out.push_back((char)(0xC0 | (c >> 6)));
            out.push_back((char)(0x80 | (c & 0x3F)));
        } else {
            out.push_back((char)(0xE0 | (c >> 12)));
            out.push_back((char)(0x80 | ((c >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// ===== Загрузка il2cpp-api (DobbySymbolResolver) =====
// ---------------------------------------------------------------------------
void InitIl2cppAPI() {
#define LOAD_IL2CPP_SYM(name)                                                        \
    do {                                                                             \
        il2cpp_##name = (decltype(il2cpp_##name))                                    \
            DobbySymbolResolver("libil2cpp.so", "il2cpp_" #name);                    \
        if (il2cpp_##name) LOGI("il2cpp_" #name " loaded at %p", (void*)il2cpp_##name); \
        else               LOGE("il2cpp_" #name " NOT FOUND");                       \
    } while (0)

    LOAD_IL2CPP_SYM(domain_get);
    LOAD_IL2CPP_SYM(domain_assembly_open);
    LOAD_IL2CPP_SYM(assembly_get_image);
    LOAD_IL2CPP_SYM(class_from_name);
    LOAD_IL2CPP_SYM(class_get_method_from_name);
    LOAD_IL2CPP_SYM(array_new);
    LOAD_IL2CPP_SYM(value_box);
    LOAD_IL2CPP_SYM(runtime_invoke);
    LOAD_IL2CPP_SYM(get_corlib);
    LOAD_IL2CPP_SYM(thread_attach);
    LOAD_IL2CPP_SYM(object_unbox);
    LOAD_IL2CPP_SYM(class_get_type);
    LOAD_IL2CPP_SYM(type_get_object);
    LOAD_IL2CPP_SYM(class_get_fields);
    LOAD_IL2CPP_SYM(field_get_name);
    LOAD_IL2CPP_SYM(field_get_offset);
    LOAD_IL2CPP_SYM(domain_get_assemblies);
    LOAD_IL2CPP_SYM(string_new);
    LOAD_IL2CPP_SYM(class_get_name);
    LOAD_IL2CPP_SYM(field_get_value);
    LOAD_IL2CPP_SYM(field_set_value);
    LOAD_IL2CPP_SYM(field_get_type);
    LOAD_IL2CPP_SYM(object_new);
    LOAD_IL2CPP_SYM(class_get_methods);
    LOAD_IL2CPP_SYM(method_get_name);
    LOAD_IL2CPP_SYM(method_get_param_count);
    LOAD_IL2CPP_SYM(method_get_param);
    LOAD_IL2CPP_SYM(type_get_name);
    LOAD_IL2CPP_SYM(free);

#undef LOAD_IL2CPP_SYM

    if (!il2cpp_domain_get || !il2cpp_class_from_name || !il2cpp_class_get_method_from_name)
        LOGE("Failed to resolve il2cpp-api symbols — проверь экспорты libil2cpp.so");
}
