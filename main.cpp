#include "php.h"
#include "zend_attributes.h"
#include "zend_compile.h"
#include <map>
#include <string>
#include<iostream>
#include <set>
#include<vector>

#define SPEM_DEBUG 0

static zend_op_array *(*orig_compile_file)(zend_file_handle *file_handle, int type);

static std::map<std::string, void*> dls;
static std::map<std::string, std::map<std::string, zif_handler>> funcs;

void* load_dl(const std::string& file) {
    if (dls.contains(file)) {
        return dls[file];
    }
#if SPEM_DEBUG
    std::cout << "Loading library " << file << std::endl;
#endif
    void *lib = dlopen(file.c_str(), RTLD_NOW);
    if (!lib) {
        std::cout << "Could not load library " << file << ": " << dlerror() << std::endl;
        exit(1);
    }
    dls[file] = lib;
    return lib;
}

zif_handler get_function(const std::string& file, const std::string& func) {
    // TODO multiplatform
    if (!funcs[file].contains(func)) {
        void* lib = load_dl(file);
        funcs[file][func] = (zif_handler)dlsym(lib, func.c_str());
        if (!funcs[file][func]) {
            std::cout << "Could not find C function " << func << " in file " << file << std::endl;
            // exit(1);
        }
        return funcs[file][func];
    }
    return funcs[file][func];
}

static zif_handler get_function(zend_attribute *attr) {
    const char* file = attr->args[0].value.value.str->val;
    // ReSharper disable once CppDFAArrayIndexOutOfBounds
    const char* func = attr->args[1].value.value.str->val;
    return get_function(file, func);
}

static void spem_handle(zend_function* func) {
    if (func->common.attributes) {
        zend_attribute *attr = zend_get_attribute_str(
            func->common.attributes, ZEND_STRL("spem"));

        if (attr) {
#if SPEM_DEBUG
            if (func->common.scope) {
                std::cout << "Replacing method " << func->common.scope->name->val << "::" << func->common.function_name->val << std::endl;
            } else {
                std::cout << "Replacing function " << func->common.function_name->val << std::endl;
            }
#endif
            if (zif_handler handler = get_function(attr)) {
                func->type = ZEND_INTERNAL_FUNCTION;
                func->internal_function.handler = handler;
            }
        }
    }
}

static void spem_replace(const zif_handler& handler, zend_function* orig) {
#if SPEM_DEBUG
    std::cout << "Replacing function " << orig->common.function_name->val << std::endl;
#endif
    orig->type = ZEND_INTERNAL_FUNCTION;
    orig->internal_function.handler = handler;
}

static void spem_replace(zif_handler handler, zend_class_entry* ce, zend_function* orig) {
#if SPEM_DEBUG
    std::cout << "Replacing method " << ce->name->val << "::" << orig->common.function_name->val << std::endl;
#endif
    orig->type = ZEND_INTERNAL_FUNCTION;
    orig->internal_function.handler = handler;
}

static std::set<std::string> handled_functions;
static std::set<std::string> handled_classes;

static zend_op_array *spem_compile_file(zend_file_handle *file_handle, int type) {
    zend_op_array *op_array = orig_compile_file(file_handle, type);

    if (!op_array) {
#if SPEM_DEBUG
        std::cout << "Compilation of " << file_handle->filename->val << " failed" << std::endl;
#endif
        return nullptr;
    }
    zend_string *func_name;
    void *_func;

    ZEND_HASH_MAP_FOREACH_STR_KEY_PTR(CG(function_table), func_name, _func) {
        auto *func = static_cast<zend_function *>(_func);
        if (!func_name || !func || handled_functions.contains(func_name->val) || func->type != ZEND_USER_FUNCTION) continue;
        handled_functions.insert(func_name->val);
        spem_handle(func);
    } ZEND_HASH_FOREACH_END();

    zend_string *class_name;
    void* _class;

    ZEND_HASH_MAP_FOREACH_STR_KEY_PTR(CG(class_table), class_name, _class) {
        const auto *ce = static_cast<zend_class_entry *>(_class);
        if (handled_classes.contains(class_name->val)) continue;
        handled_classes.insert(class_name->val);
        void* _method;


        ZEND_HASH_MAP_FOREACH_STR_KEY_PTR(&ce->function_table, func_name, _method) {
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
#if SPEM_DEBUG
void(* orig_execute_ex)(zend_execute_data *execute_data);

void my_execute_ex(struct _zend_execute_data * arg) {
        if (arg->func->common.function_name) {
        if (arg->func->common.scope) {
            std::cout << "Executing method " << ZSTR_VAL(arg->func->common.scope->name) << "::" << ZSTR_VAL(arg->func->common.function_name) << std::endl;
        } else {
            std::cout << "Executing function " << ZSTR_VAL(arg->func->common.function_name) << std::endl;
        }
    }
    orig_execute_ex(arg);
    if (arg->func->common.function_name) {
        if (arg->func->common.scope) {
            std::cout << "Executed method " << ZSTR_VAL(arg->func->common.scope->name) << "::" << ZSTR_VAL(arg->func->common.function_name) << std::endl;
        } else {
            std::cout << "Executed function " << ZSTR_VAL(arg->func->common.function_name) << std::endl;
        }
    }
}
#endif

static zend_result minit(int type, int module_number) {
    orig_compile_file = zend_compile_file;
    zend_compile_file = spem_compile_file;
#if SPEM_DEBUG
    orig_execute_ex = zend_execute_ex;
    zend_execute_ex = my_execute_ex;
#endif
    return SUCCESS;
}

static zend_result mshutdown(int type, int module_number) {
    if (zend_compile_file == spem_compile_file) {
        zend_compile_file = orig_compile_file;
    }
#if SPEM_DEBUG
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
