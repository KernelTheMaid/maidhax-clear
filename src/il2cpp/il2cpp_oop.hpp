#pragma once
#include <vector>
#include <string>
#include <cstring>
#include <cstdint>
#include <utility>
#include "il2cpp/il2cpp_api.hpp"   // il2cpp_* extern + layout-константы
#include "Includes/Vectors.hpp"    // Vector3/Quaternion/Color

namespace IL2CPP {

// ---------------- forward declarations ----------------
class Object;
class Method;
class String;
class Array;
class Class;

// ---------------- box primitives (impl in .cpp) ----------------
namespace detail {
    Object boxInt32(int32_t v);
    Object boxInt64(int64_t v);
    Object boxFloat(float v);
    Object boxBool (bool    v);
    Object boxVec3 (const ::Vector3&    v);
    Object boxQuat (const ::Quaternion& q);
    Object boxColor(const ::Color&      c);
}

// ============================================================
//  Object — базовый враппер для любого il2cpp-объекта
// ============================================================
class Object {
protected:
    void* ptr;
public:
    Object()              : ptr(nullptr) {}
    Object(void* p)       : ptr(p)       {}
    Object(const Object&) = default;

    operator void*() const { return ptr; }
    void* get()      const { return ptr; }
    bool  valid()    const { return ptr != nullptr; }
    void* klass()    const { return ptr ? *reinterpret_cast<void**>(ptr) : nullptr; }

    // Метод этого инстанса (self уже привязан)
    Method getMethod(const char* name, int argc = -1) const;
    // поиск перегрузки по типу param[0] (см. Class::getMethodMatch)
    Method getMethodMatch(const char* name, int argc, const char* param0Type = nullptr) const;

    Object getField (const char* name) const;
    void   setField (const char* name, Object value);

    // ---- Обычные Unity-хелперы ----
    Object getTransform()            const;
    Object getGameObject()           const;
    Object getComponent(const char* typeName) const;
    Object getComponentInChildren(const char* typeName, bool includeInactive = false) const;
    Object getComponentInParent  (const char* typeName, bool includeInactive = false) const;

    ::Vector3    getPosition() const;
    ::Quaternion getRotation() const;
    void         setPosition(const ::Vector3& p);
    void         setRotation(const ::Quaternion& q);

    String getName() const;
};

// ============================================================
//  toIl2cppObj — универсальный конвертер аргументов в il2cpp
//  (определено до Method, чтобы variadic-шаблон его видел)
// ============================================================
inline void* toIl2cppObj(void* p)              { return p; }
inline void* toIl2cppObj(const Object& o)      { return o.get(); }
inline void* toIl2cppObj(const char* s)        { return il2cpp_string_new ? il2cpp_string_new(s) : nullptr; }
inline void* toIl2cppObj(const std::string& s) { return il2cpp_string_new ? il2cpp_string_new(s.c_str()) : nullptr; }
inline void* toIl2cppObj(int8_t  v)            { return detail::boxInt32(v).get(); }
inline void* toIl2cppObj(int16_t v)            { return detail::boxInt32(v).get(); }
inline void* toIl2cppObj(int32_t v)            { return detail::boxInt32(v).get(); }
inline void* toIl2cppObj(int64_t v)            { return detail::boxInt64(v).get(); }
inline void* toIl2cppObj(float   v)            { return detail::boxFloat(v).get(); }
inline void* toIl2cppObj(bool    v)            { return detail::boxBool (v).get(); }
inline void* toIl2cppObj(const ::Vector3&    v) { return detail::boxVec3 (v).get(); }
inline void* toIl2cppObj(const ::Quaternion& q) { return detail::boxQuat (q).get(); }
inline void* toIl2cppObj(const ::Color&      c) { return detail::boxColor(c).get(); }

// ============================================================
//  Method — обёртка над MethodInfo* + self
// ============================================================
class Method {
    void* mi;
    void* self;
public:
    Method()                                : mi(nullptr), self(nullptr) {}
    Method(void* m, void* s = nullptr)      : mi(m), self(s) {}
    operator void*() const { return mi; }
    void* get()            const { return mi; }
    void* getSelf()        const { return self; }
    bool  valid()          const { return mi != nullptr; }
    void* functionPointer() const;

    // Явный вызов через il2cpp_runtime_invoke (безопасно, с боксом аргументов)
    Object invokeV(std::vector<void*> params) const;

    template<typename... Args>
    Object invoke(Args&&... args) const {
        std::vector<void*> params;
        params.reserve(sizeof...(Args));
        (params.push_back(toIl2cppObj(std::forward<Args>(args))), ...);
        return invokeV(std::move(params));
    }

    template<typename... Args>
    Object operator()(Args&&... args) const {
        return invoke(std::forward<Args>(args)...);
    }
};

// ============================================================
//  String
// ============================================================
class String : public Object {
public:
    String()               = default;
    String(void* p)        : Object(p) {}
    String(const char* s);
    String(const std::string& s);
    String(const Object& o): Object(o.get()) {}
    
    std::string toUtf8()  const;
    int32_t     length()  const;
};

// ============================================================
//  Array
// ============================================================
class Array : public Object {
public:
    Array()        = default;
    Array(void* p) : Object(p) {}
    Array(const Object& o): Object(o.get()) {}
    
    uint32_t length() const;
    Object   at(uint32_t i) const;
    void     set(uint32_t i, Object v);
    std::vector<Object> toVector() const;
};

// ============================================================
//  Class — Il2CppClass*
// ============================================================
class Class {
    void* k;
public:
    explicit Class(void* klass) : k(klass) {}
    operator void*() const { return k; }
    void* get()   const { return k; }
    bool  valid() const { return k != nullptr; }

    Method getMethod(const char* name, int argc = -1) const;
    // поиск перегрузки: имя + количество параметров + тип param[0]
    // (il2cpp_class_get_method_from_name молча возвращает первую попавшуюся)
    Method getMethodMatch(const char* name, int argc, const char* param0Type = nullptr) const;
    Object getTypeObject() const;

    static Class fromName(const char* assembly, const char* ns, const char* name);
};

// ============================================================
//  Free helpers
// ============================================================
inline String monoString(const char* s)        { return String(s); }
inline String monoString(const std::string& s) { return String(s); }

Class  getClass(const char* assembly, const char* ns, const char* name);
Object getTypeObject(Class k);
Object getTypeObject(const char* fullName);            // "UnityEngine.Renderer"

Array  findObjectsOfType(Class k);
Array  findObjectsOfType(const char* fullNameOrType);  // "Renderer" / "UnityEngine.Renderer"
Array  findObjectsOfType(const String& s);
Array  findObjectsOfTypeAll(Class k);

template<typename T = Object>
std::vector<T> ToVector(const Array& arr) {
    std::vector<T> v;
    v.reserve(arr.length());
    for (uint32_t i = 0; i < arr.length(); ++i) v.push_back(T(arr.at(i).get()));
    return v;
}

// ---- алиасы для читаемости (как в твоём примере) ----
using Component    = Object;
using GameObject   = Object;
using Transform    = Object;
using MonoBehaviour = Object;
using IL2ARRAY     = Array;
using IL2STRING    = String;

// На случай, если понадобится ручная привязка треда к domain
void ensureAttached();

void* resolveClassAnywherePublic(const char* fullName);
} // namespace IL2CPP
