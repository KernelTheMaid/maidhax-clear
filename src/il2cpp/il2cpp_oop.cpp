#include "il2cpp/il2cpp_oop.hpp"
#include <unordered_map>
#include <mutex>
#include <sstream>
#include <cstring>

namespace IL2CPP {

// ================= thread attach =================
void ensureAttached() {
    static thread_local bool attached = false;
    if (attached) return;
    if (!il2cpp_domain_get || !il2cpp_thread_attach) return;
    void* d = il2cpp_domain_get();
    if (!d) return;
    il2cpp_thread_attach(d);
    attached = true;
}

// ================= кеши =================
namespace {
    std::mutex g_mx;
    std::unordered_map<std::string, void*> g_classCache;
    std::unordered_map<std::string, void*> g_methodCache;
    
}

// ================= работа с классами =================
static void* getImage(const char* assembly) {
    void* domain = il2cpp_domain_get ? il2cpp_domain_get() : nullptr;
    if (!domain || !il2cpp_domain_assembly_open || !il2cpp_assembly_get_image) return nullptr;
    void* asm_ = il2cpp_domain_assembly_open(domain, assembly);
    return asm_ ? il2cpp_assembly_get_image(asm_) : nullptr;
}

void* resolveClass(const char* assembly, const char* ns, const char* name) {
    std::string key = std::string(assembly ? assembly : "") + "|" + (ns ? ns : "") + "|" + name;
    {   std::lock_guard<std::mutex> lk(g_mx);
        auto it = g_classCache.find(key);
        if (it != g_classCache.end()) return it->second;
    }
    void* img = getImage(assembly);
    if (!img) return nullptr;
    void* k = il2cpp_class_from_name(img, ns ? ns : "", name);
    if (k) { std::lock_guard<std::mutex> lk(g_mx); g_classCache[key] = k; }
    return k;
}

// ищет класс по имени во всех загруженных сборках, пробуя все возможные
// разбиения "A.B.C" на (namespace, name). Также пробует префиксы UnityEngine*.
void* resolveClassAnywhere(const char* fullName) {
    {   std::lock_guard<std::mutex> lk(g_mx);
        auto it = g_classCache.find(fullName);
        if (it != g_classCache.end()) return it->second;
    }
    void* domain = il2cpp_domain_get ? il2cpp_domain_get() : nullptr;
    if (!domain) return nullptr;

    std::vector<std::pair<std::string, std::string>> cand;
    std::string s = fullName;
    cand.push_back({"", s});
    for (size_t p = 0; p < s.size(); ++p)
        if (s[p] == '.') cand.push_back({s.substr(0, p), s.substr(p + 1)});
    cand.push_back({"UnityEngine",    s});
    cand.push_back({"UnityEngine.UI", s});

    const void** asms = nullptr;
    size_t n = 0;
    if (il2cpp_domain_get_assemblies) asms = il2cpp_domain_get_assemblies(domain, &n);

    if (asms) {
        for (auto& c : cand) {
            for (size_t i = 0; i < n; ++i) {
                void* img = il2cpp_assembly_get_image(const_cast<void*>(asms[i]));
                if (!img) continue;
                void* k = il2cpp_class_from_name(img, c.first.c_str(), c.second.c_str());
                if (k) {
                    std::lock_guard<std::mutex> lk(g_mx);
                    g_classCache[fullName] = k;
                    return k;
                }
            }
        }
    }
    return nullptr;
}

// ================= Class =================
Method Class::getMethod(const char* name, int argc) const {
    if (!k) return {};
    return Method(il2cpp_class_get_method_from_name(k, name, argc), nullptr);
}

Method Class::getMethodMatch(const char* name, int argc, const char* param0Type) const {
    if (!k) return {};
    if (!param0Type) return getMethod(name, argc);
    if (!il2cpp_class_get_methods || !il2cpp_method_get_name ||
        !il2cpp_method_get_param_count || !il2cpp_method_get_param ||
        !il2cpp_type_get_name)
        return getMethod(name, argc);

    void* iter = nullptr;
    while (void* mi = il2cpp_class_get_methods(k, &iter)) {
        const char* mn = il2cpp_method_get_name(mi);
        if (!mn || strcmp(mn, name) != 0) continue;
        if (argc >= 0 && (int)il2cpp_method_get_param_count(mi) != argc) continue;

        void* pt = il2cpp_method_get_param(mi, 0);
        if (!pt) continue;
        const char* tn = il2cpp_type_get_name(pt);
        if (!tn) continue;
        bool match = (strcmp(tn, param0Type) == 0);
        if (il2cpp_free) il2cpp_free((void*)tn);
        if (match) return Method(mi, nullptr);
    }
    return {};
}

Object Class::getTypeObject() const {
    if (!k || !il2cpp_class_get_type || !il2cpp_type_get_object) return {};
    void* t = il2cpp_class_get_type(k);
    return t ? Object(il2cpp_type_get_object(t)) : Object{};
}

Class Class::fromName(const char* assembly, const char* ns, const char* name) {
    return Class(resolveClass(assembly, ns, name));
}

Class getClass(const char* assembly, const char* ns, const char* name) {
    return Class::fromName(assembly, ns, name);
}
Object getTypeObject(Class k) { return k.getTypeObject(); }

Object getTypeObject(const char* fullName) {
    // 1) пробуем System.Type.GetType(string) — работает для fully-qualified имён
    if (il2cpp_get_corlib && il2cpp_class_from_name && il2cpp_runtime_invoke) {
        void* corlib = il2cpp_get_corlib();
        void* typeClass = corlib ? il2cpp_class_from_name(corlib, "System", "Type") : nullptr;
        void* mi = typeClass ? il2cpp_class_get_method_from_name(typeClass, "GetType", 1) : nullptr;
        if (mi) {
            String s(fullName);
            void* exc = nullptr;
            void* params[1] = { s.get() };
            void* r = il2cpp_runtime_invoke(mi, nullptr, params, &exc);
            if (!exc && r) return Object(r);
        }
    }
    // 2) поиск по всем сборкам
    if (void* k = resolveClassAnywhere(fullName)) return Class(k).getTypeObject();
    return {};
}

// ================= Object =================
Method Object::getMethod(const char* name, int argc) const {
    if (!ptr) return {};
    void* k = klass();
    if (!k) return {};

    std::ostringstream os; os << k << '|' << name << '|' << argc;
    std::string key = os.str();

    {   std::lock_guard<std::mutex> lk(g_mx);
        auto it = g_methodCache.find(key);
        if (it != g_methodCache.end()) return Method(it->second, ptr);
    }
    void* mi = il2cpp_class_get_method_from_name(k, name, argc);
    if (mi) { std::lock_guard<std::mutex> lk(g_mx); g_methodCache[key] = mi; }
    return Method(mi, ptr);
}

Method Object::getMethodMatch(const char* name, int argc, const char* param0Type) const {
    if (!ptr) return {};
    if (!param0Type) return getMethod(name, argc);
    void* k = klass();
    if (!k) return {};
    if (!il2cpp_class_get_methods || !il2cpp_method_get_name ||
        !il2cpp_method_get_param_count || !il2cpp_method_get_param ||
        !il2cpp_type_get_name)
        return getMethod(name, argc);

    void* iter = nullptr;
    while (void* mi = il2cpp_class_get_methods(k, &iter)) {
        const char* mn = il2cpp_method_get_name(mi);
        if (!mn || strcmp(mn, name) != 0) continue;
        if (argc >= 0 && (int)il2cpp_method_get_param_count(mi) != argc) continue;

        void* pt = il2cpp_method_get_param(mi, 0);
        if (!pt) continue;
        const char* tn = il2cpp_type_get_name(pt);
        if (!tn) continue;
        bool match = (strcmp(tn, param0Type) == 0);
        if (il2cpp_free) il2cpp_free((void*)tn);
        if (match) return Method(mi, ptr);
    }
    return {};
}

Object Object::getField(const char* name) const {
    if (!ptr) return {};
    void* k = klass();
    if (!k || !il2cpp_class_get_fields) return {};
    void* iter = nullptr;
    while (void* f = il2cpp_class_get_fields(k, &iter)) {
        const char* fn = il2cpp_field_get_name(f);
        if (fn && std::strcmp(fn, name) == 0) {
            void* value = nullptr;
            il2cpp_field_get_value(ptr, f, &value); // читаем реальное значение
            return Object(value);
        }
    }
    return {};
}

void Object::setField(const char* name, Object value) {
    if (!ptr) return;
    void* k = klass();
    if (!k || !il2cpp_class_get_fields) return;
    void* iter = nullptr;
    while (void* f = il2cpp_class_get_fields(k, &iter)) {
        const char* fn = il2cpp_field_get_name(f);
        if (fn && std::strcmp(fn, name) == 0) {
            void* v = value.get();
            il2cpp_field_set_value(ptr, f, &v);
            return;
        }
    }
}
void* resolveClassAnywherePublic(const char* fullName) {
    return resolveClassAnywhere(fullName);
}

// ================= Unity-хелперы =================
Object Object::getTransform() const {
    auto m = getMethod("get_transform", 0);
    return m.valid() ? m() : Object{};
}
Object Object::getGameObject() const {
    auto m = getMethod("get_gameObject", 0);
    return m.valid() ? m() : Object{};
}
Object Object::getComponent(const char* typeName) const {
    Object t = getTypeObject(typeName);
    if (!t.valid()) return {};
    auto m = getMethod("GetComponent", 1);
    return m.valid() ? m(t) : Object{};
}
Object Object::getComponentInChildren(const char* typeName, bool includeInactive) const {
    Object t = getTypeObject(typeName);
    if (!t.valid()) return {};
    if (auto m = getMethod("GetComponentInChildren", 2); m.valid()) return m(t, includeInactive);
    if (auto m = getMethod("GetComponentInChildren", 1); m.valid()) return m(t);
    return {};
}
Object Object::getComponentInParent(const char* typeName, bool includeInactive) const {
    Object t = getTypeObject(typeName);
    if (!t.valid()) return {};
    if (auto m = getMethod("GetComponentInParent", 2); m.valid()) return m(t, includeInactive);
    if (auto m = getMethod("GetComponentInParent", 1); m.valid()) return m(t);
    return {};
}

::Vector3 Object::getPosition() const {
    auto m = getMethod("get_position", 0);
    if (!m.valid()) return {};
    Object boxed = m();
    if (!boxed.valid() || !il2cpp_object_unbox) return {};
    auto* v = static_cast<::Vector3*>(il2cpp_object_unbox(boxed.get()));
    return v ? *v : ::Vector3{};
}
::Quaternion Object::getRotation() const {
    auto m = getMethod("get_rotation", 0);
    if (!m.valid()) return {};
    Object boxed = m();
    if (!boxed.valid() || !il2cpp_object_unbox) return {};
    auto* q = static_cast<::Quaternion*>(il2cpp_object_unbox(boxed.get()));
    return q ? *q : ::Quaternion{};
}
void Object::setPosition(const ::Vector3& p) {
    if (auto m = getMethod("set_position_Injected", 1); m.valid()) {
        // _Injected принимает указатель на структуру
        m(const_cast<::Vector3*>(&p));
        return;
    }
    // fallback на обычный set_position (сработает не всегда)
    if (auto m = getMethod("set_position", 1); m.valid()) m(p);
}
void Object::setRotation(const ::Quaternion& q) {
    if (auto m = getMethod("set_rotation_Injected", 1); m.valid()) {
        m(const_cast<::Quaternion*>(&q));
        return;
    }
    if (auto m = getMethod("set_rotation", 1); m.valid()) m(q);
}
String Object::getName() const {
    auto m = getMethod("get_name", 0);
    return m.valid() ? String(m().get()) : String{};
}

// ================= Method =================
void* Method::functionPointer() const {
    return mi ? *reinterpret_cast<void**>(mi) : nullptr;
}

Object Method::invokeV(std::vector<void*> params) const {
    ensureAttached();
    if (!mi || !il2cpp_runtime_invoke) return {};
    void* exc = nullptr;
    void* r = il2cpp_runtime_invoke(mi, self, params.empty() ? nullptr : params.data(), &exc);
    if (exc) return {};
    return Object(r);
}

// ================= String =================
String::String(const char* s) {
    if (il2cpp_string_new)                          ptr = il2cpp_string_new(s);
    else                                            ptr = nullptr;
}
String::String(const std::string& s) : String(s.c_str()) {}

int32_t String::length() const {
    return ptr ? *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(ptr) + kStringLengthOffset) : 0;
}
std::string String::toUtf8() const { return Il2CppStringToUtf8(ptr); }

// ================= Array =================
uint32_t Array::length() const {
    return ptr ? *reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(ptr) + kArrayLengthOffset) : 0;
}
Object Array::at(uint32_t i) const {
    if (!ptr || i >= length()) return {};
    auto** items = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(ptr) + kArrayFirstItemOffset);
    return Object(items[i]);
}
void Array::set(uint32_t i, Object v) {
    if (!ptr || i >= length()) return;
    auto** items = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(ptr) + kArrayFirstItemOffset);
    items[i] = v.get();
}
std::vector<Object> Array::toVector() const {
    std::vector<Object> out;
    out.reserve(length());
    for (uint32_t i = 0; i < length(); ++i) out.push_back(at(i));
    return out;
}

// ================= Boxing =================
namespace {
    template<class T>
    Object boxValue(const char* corlibNs, const char* corlibName, const T& v) {
        if (!il2cpp_get_corlib || !il2cpp_value_box) return {};
        void* corlib = il2cpp_get_corlib();
        if (!corlib) return {};
        void* k = il2cpp_class_from_name(corlib, corlibNs, corlibName);
        if (!k) return {};
        T local = v;
        return Object(il2cpp_value_box(k, &local));
    }
    template<class T>
    Object boxStruct(const char* assembly, const char* ns, const char* name, const T& v) {
        if (!il2cpp_value_box) return {};
        void* k = resolveClass(assembly, ns, name);
        if (!k) return {};
        T local = v;
        return Object(il2cpp_value_box(k, &local));
    }
}

namespace detail {
    Object boxInt32(int32_t v) { return boxValue("System", "Int32",   v); }
    Object boxInt64(int64_t v) { return boxValue("System", "Int64",   v); }
    Object boxFloat(float   v) { return boxValue("System", "Single",  v); }
    Object boxBool (bool    v) { return boxValue("System", "Boolean", v); }
    Object boxVec3 (const ::Vector3&    v) { return boxStruct("UnityEngine.CoreModule", "UnityEngine", "Vector3",    v); }
    Object boxQuat (const ::Quaternion& q) { return boxStruct("UnityEngine.CoreModule", "UnityEngine", "Quaternion", q); }
    Object boxColor(const ::Color&      c) { return boxStruct("UnityEngine.CoreModule", "UnityEngine", "Color",      c); }
}

// ================= FindObjectsOfType =================
static Array invokeFind(void* typeObj, const char* methodName) {
    void* uo = resolveClass("UnityEngine.CoreModule", "UnityEngine", "Object");
    if (!uo || !typeObj) return {};
    if (void* mi = il2cpp_class_get_method_from_name(uo, methodName, 1)) {
        void* exc = nullptr;
        void* params[1] = { typeObj };
        void* r = il2cpp_runtime_invoke(mi, nullptr, params, &exc);
        if (!exc && r) return Array(r);
    }
    return {};
}

Array findObjectsOfType(Class k) {
    ensureAttached();
    if (!k.valid()) return {};
    Object t = k.getTypeObject();
    if (!t.valid()) return {};
    if (Array a = invokeFind(t.get(), "FindObjectsOfType"); a.valid()) return a;
    return invokeFind(t.get(), "FindObjectsByType");
}

Array findObjectsOfType(const char* fullNameOrType) {
    ensureAttached();
    Object t = getTypeObject(fullNameOrType);
    if (!t.valid()) return {};
    if (Array a = invokeFind(t.get(), "FindObjectsOfType"); a.valid()) return a;
    return invokeFind(t.get(), "FindObjectsByType");
}

Array findObjectsOfType(const String& s) { return findObjectsOfType(s.toUtf8().c_str()); }

Array findObjectsOfTypeAll(Class k) {
    ensureAttached();
    if (!k.valid()) return {};
    Object t = k.getTypeObject();
    if (!t.valid()) return {};
    return invokeFind(t.get(), "FindObjectsOfTypeAll");
}

} // namespace IL2CPP
