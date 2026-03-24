#include "php.h"
#include "zend_attributes.h"
#include <string>
#include <regex>
#include <set>
static zif_handler get_function(const std::string& func);
#ifdef HAVE_DLFCN_H
#include <dlfcn.h>
static zif_handler get_function(const std::string& func) {
    return (zif_handler)dlsym(nullptr, func.c_str());
}
#elifdef PHP_WIN32
#include <windows.h>
static zif_handler get_function(const std::string& func)
{
    return (zif_handler)GetProcAddress(GetModuleHandleA(nullptr), func.c_str());
}
#else
#error Could not find dynamic loading mechanism
#endif

#define SPEM_DEBUG 0

static zend_op_array *(*orig_compile_file)(zend_file_handle *file_handle, int type);

static zif_handler get_function(zend_function* func, zend_attribute *attr) {
    std::string func_name;
    if (attr->argc < 1 || zval_get_type(&attr->args[0].value) != IS_STRING) {
        if (func->common.scope) {
            func_name = std::string(func->common.scope->name->val) + "::" + std::string(func->common.function_name->val);
        } else {
            func_name = func->common.function_name->val;
        }
        func_name = "spem_" + std::regex_replace(func_name, std::regex("[^a-zA-Z0-9]+"), "_");
    } else {
        func_name = attr->args[0].value.value.str->val;
    }
    const zif_handler ret = get_function(func_name);
    if (!ret)
    {
        if (func->common.scope) {
            php_error_docref(nullptr, E_WARNING, "Could not find C function %s for PHP method %s::%s", func_name.c_str(), func->common.scope->name->val, func->common.function_name->val);
        } else {
            php_error_docref(nullptr,  E_WARNING, "Could not find C function %s for PHP function %s", func_name.c_str(), func->common.function_name->val);
        }
    }
    return ret;
}

static void spem_handle(zend_function* func) {
    if (func->common.attributes) {
        zend_attribute *attr = zend_get_attribute_str(
            func->common.attributes, ZEND_STRL("spem"));

        if (attr) {
#if SPEM_DEBUG
            if (func->common.scope) {
                php_error_docref(nullptr, E_NOTICE, "Replacing method %s::%s", func->common.scope->name->val, func->common.function_name->val);
            } else {
                php_error_docref(nullptr, E_NOTICE, "Replacing function %s", func->common.function_name->val);
            }
#endif
            if (zif_handler handler = get_function(func, attr)) {
                func->type = ZEND_INTERNAL_FUNCTION;
                func->internal_function.handler = handler;
            }
        }
    }
}

static std::set<std::string> handled_functions;
static std::set<std::string> handled_classes;

static zend_op_array *spem_compile_file(zend_file_handle *file_handle, int type) {
    zend_op_array *op_array = orig_compile_file(file_handle, type);

    if (!op_array) {
        php_error_docref(nullptr, E_WARNING, "Could not compile %s", file_handle->filename->val);
        return nullptr;
    }
    void *_func;

    ZEND_HASH_MAP_FOREACH_PTR(CG(function_table), _func) {
        auto *func = static_cast<zend_function *>(_func);
        if (handled_functions.contains(func->common.function_name->val) || func->type != ZEND_USER_FUNCTION) continue;
        handled_functions.insert(func->common.function_name->val);
        spem_handle(func);
    } ZEND_HASH_FOREACH_END();

    void* _class;

    ZEND_HASH_MAP_FOREACH_PTR(CG(class_table), _class) {
        const auto *ce = static_cast<zend_class_entry *>(_class);
        if (handled_classes.contains(ce->name->val)) continue;
        handled_classes.insert(ce->name->val);
        void* _method;


        ZEND_HASH_MAP_FOREACH_PTR(&ce->function_table, _method) {
            auto* func = static_cast<zend_function *>(_method);
            spem_handle(func);
        } ZEND_HASH_FOREACH_END();

        void* _property;
        ZEND_HASH_MAP_FOREACH_PTR(&ce->properties_info, _property) {
            const auto* property = static_cast<zend_property_info *>(_property);
            if (property->hooks && property->hooks[0] != nullptr) {
                spem_handle(property->hooks[0]);
            }
            if (property->hooks && property->hooks[1] != nullptr) {
                spem_handle(property->hooks[1]);
            }
        } ZEND_HASH_FOREACH_END();
    } ZEND_HASH_FOREACH_END();

    return op_array;
}
#if SPEM_DEBUG == 2
void(* orig_execute_ex)(zend_execute_data *execute_data);

void my_execute_ex(struct _zend_execute_data * arg) {
    if (arg->func->common.function_name) {
        if (arg->func->common.scope) {
            php_error_docref(nullptr, E_NOTICE, "Executing method %s::%s", arg->func->common.scope->name->val, arg->func->common.function_name->val);
        } else {
            php_error_docref(nullptr, E_NOTICE, "Executing function %s", arg->func->common.function_name->val);
        }
    }
    orig_execute_ex(arg);
    if (arg->func->common.function_name)
    {
        if (arg->func->common.scope) {
            php_error_docref(nullptr, E_NOTICE, "Executed method %s::%s", arg->func->common.scope->name->val, arg->func->common.function_name->val);
        } else {
            php_error_docref(nullptr, E_NOTICE, "Executed function %s", arg->func->common.function_name->val);
        }
    }
}
#endif

static zend_result minit(int type, int module_number) {
    orig_compile_file = zend_compile_file;
    zend_compile_file = spem_compile_file;
#if SPEM_DEBUG == 2
    orig_execute_ex = zend_execute_ex;
    zend_execute_ex = my_execute_ex;
#endif
    return SUCCESS;
}

static zend_result mshutdown(int type, int module_number) {
    if (zend_compile_file == spem_compile_file) {
        zend_compile_file = orig_compile_file;
    }
#if SPEM_DEBUG == 2
    if (zend_execute_ex == my_execute_ex) {
        zend_execute_ex = orig_execute_ex;
    }
#endif
    return SUCCESS;
}

extern "C" {
#ifndef ZEND_DEBUG
#define ZEND_DEBUG 0
#endif
    static zend_module_entry module_entry = {
        .size = sizeof(zend_module_entry),
        .zend_api = ZEND_MODULE_API_NO,
        .zend_debug = ZEND_DEBUG,
        .zts = USING_ZTS,
        .name = "spem",
        .module_startup_func = minit,
        .module_shutdown_func = mshutdown,
        .version = "0.0.0",
        .build_id = ZEND_MODULE_BUILD_ID,
    };
    ZEND_DLEXPORT zend_module_entry *get_module(void) {
        return &module_entry;
    }
}
