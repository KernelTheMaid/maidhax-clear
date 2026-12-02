#pragma once
// ---------------------------------------------------------------------------
// Общий il2cpp-api слой: extern-указатели на экспорты libil2cpp.so,
// утилиты строк/массивов и их загрузка через DobbySymbolResolver.
// Игра-независимый код — используется модулями и oop-обёрткой.
// ---------------------------------------------------------------------------
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cinttypes>
#include <string>
#include <vector>
#include <mutex>
#include <utility>

// ---------------- inline: читаемость памяти (кэш /proc/self/maps) ----------
inline bool isMemoryReadable(uintptr_t addr, size_t len) {
    static std::vector<std::pair<uintptr_t, uintptr_t>> regions;
    static std::mutex mx;
    static uint32_t calls = 0;

    std::lock_guard<std::mutex> lock(mx);
    if (++calls % 64 == 1 || regions.empty()) {
        regions.clear();
        FILE* fp = fopen("/proc/self/maps", "r");
        if (fp) {
            char line[512];
            while (fgets(line, sizeof(line), fp)) {
                uint64_t s = 0, e = 0;
                char perms[8] = {0};
                if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &s, &e, perms) == 3 && perms[0] == 'r')
                    regions.push_back({(uintptr_t)s, (uintptr_t)e});
            }
            fclose(fp);
        }
    }
    for (const auto& r : regions)
        if (addr >= r.first && addr + len <= r.second) return true;
    return false;
}

// ---------------- inline: layout-константы il2cpp-объектов ------------------
inline uintptr_t kArrayLengthOffset    = 0x18;
inline uintptr_t kArrayFirstItemOffset = 0x20;
inline uintptr_t kStringLengthOffset   = 0x10;
inline uintptr_t kStringCharsOffset    = 0x14;

// ---------------- il2cpp-api (extern, грузится через DobbySymbolResolver) --
extern void* (*il2cpp_domain_get)();
extern void* (*il2cpp_domain_assembly_open)(void* domain, const char* name);
extern void* (*il2cpp_assembly_get_image)(void* assembly);
extern void* (*il2cpp_class_from_name)(void* image, const char* ns, const char* name);
extern void* (*il2cpp_class_get_method_from_name)(void* klass, const char* name, int argc);
extern void* (*il2cpp_array_new)(void* elementClass, size_t length);
extern void* (*il2cpp_value_box)(void* klass, void* data);
extern void* (*il2cpp_runtime_invoke)(void* method, void* obj, void** params, void** exc);
extern void* (*il2cpp_get_corlib)();
extern void* (*il2cpp_thread_attach)(void* domain);
extern void* (*il2cpp_object_unbox)(void* obj);
extern void* (*il2cpp_class_get_type)(void* klass);
extern void* (*il2cpp_type_get_object)(const void* type);
extern void* (*il2cpp_class_get_fields)(void* klass, void** iter);
extern int32_t (*il2cpp_field_get_offset)(void* field);
extern const char* (*il2cpp_class_get_name)(void* klass);
extern const void** (*il2cpp_domain_get_assemblies)(void* domain, size_t* size);
extern void*        (*il2cpp_string_new)(const char* str);
extern const char* (*il2cpp_field_get_name)(void* field);
extern void* (*il2cpp_field_get_type)(void* field);
extern void  (*il2cpp_field_get_value)(void* obj, void* field, void* value);
extern void  (*il2cpp_field_set_value)(void* obj, void* field, void* value);
extern void* (*il2cpp_object_new)(void* klass);
extern void* (*il2cpp_class_get_methods)(void* klass, void** iter);
extern const char* (*il2cpp_method_get_name)(void* method);
extern uint32_t (*il2cpp_method_get_param_count)(void* method);
extern void* (*il2cpp_method_get_param)(void* method, uint32_t index);
extern const char* (*il2cpp_type_get_name)(const void* type);
extern void  (*il2cpp_free)(void* ptr);

// ---------------- утилиты ---------------------------------------------------
std::string Il2CppStringToUtf8(void* il2cppString);
std::vector<void*> ArrayToVector(void* array);

void InitIl2cppAPI();
