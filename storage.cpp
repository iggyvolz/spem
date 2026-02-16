#include "php.h"
#include <map>
#include <typeindex>
#include <variant>
#include<iostream>
static std::map<std::type_index, std::map<zend_long, std::variant<void*, const void*>>> storage;
#define SPEM_DEBUG 0

#if SPEM_DEBUG
#include <cxxabi.h>
static std::string demangle_type_name(const char* mangled) {
    int status = 0;
    char* demangled = abi::__cxa_demangle(mangled, nullptr, nullptr, &status);
    std::string out = (status == 0 && demangled) ? demangled : mangled;
    std::free(demangled);
    return out;
}

static std::string pretty_type_name(const std::type_info& ti) {
    return demangle_type_name(ti.name());
}
#endif


void storage_put(uint32_t object_id, const std::type_info& type, void* data) {
#if SPEM_DEBUG
    std::cout << "Putting " << pretty_type_name(type) << " with id " << object_id << std::endl;
#endif
    storage[type][object_id] = data;
}
void storage_put(uint32_t object_id, const std::type_info& type, const void* data) {
#if SPEM_DEBUG
    std::cout << "Putting constant " << pretty_type_name(type) << " with id " << object_id << std::endl;
#endif
    storage[type][object_id] = data;
}
void* storage_get(uint32_t object_id, const std::type_info& type) {
#if SPEM_DEBUG
    std::cout << "Getting " << pretty_type_name(type) << " with id " << object_id << std::endl;
#endif
    if (!storage[type].contains(object_id)) {
        return nullptr;
    }
    if (std::holds_alternative<void*>(storage[type][object_id])) {
        return std::get<void*>(storage[type][object_id]);
    }
    return nullptr;
}
const void* storage_get_const(uint32_t object_id, const std::type_info& type) {
#if SPEM_DEBUG
    std::cout << "Getting constant " << pretty_type_name(type) << " with id " << object_id << std::endl;
#endif
    if (!storage[type].contains(object_id)) {
        return nullptr;
    }
    if (std::holds_alternative<void*>(storage[type][object_id])) {
        return std::get<void*>(storage[type][object_id]);
    }
    return std::get<const void*>(storage[type][object_id]);
}
void* storage_remove(uint32_t object_id, const std::type_info& type) {
#if SPEM_DEBUG
    std::cout << "Removing " << pretty_type_name(type) << " with id " << object_id << std::endl;
#endif
    if (!storage[type].contains(object_id)) {
        return nullptr;
    }
    void* obj = nullptr;
    if (std::holds_alternative<void*>(storage[type][object_id])) {
        obj = std::get<void*>(storage[type][object_id]);
    }
    storage[type].erase(object_id);
    return obj;
}