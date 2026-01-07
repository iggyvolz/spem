#include "php.h"
#include "zend_attributes.h"
#include<iostream>

static void(* original_zend_execute_ex)(zend_execute_data *execute_data) = nullptr;

void my_zend_execute_ex(zend_execute_data * execute_data) {

    if (execute_data->func->common.attributes) {
        zend_attribute *attr = zend_get_attribute_str(execute_data->func->common.attributes, ZEND_STRL("spem"));
        if (attr && attr->argc >= 2) {
            const char* file = attr->args[0].value.value.str->val;
            // ReSharper disable once CppDFAArrayIndexOutOfBounds
            const char* func = attr->args[1].value.value.str->val;
            void* lib = dlopen(file, RTLD_NOW);
            if (!lib) {
                std::cout << "Could not load library " << file << ": " << dlerror() << std::endl;
                exit(1);
            }
            // ReSharper disable once CppCStyleCast
            if (auto *func_ptr = (void (*)(zend_execute_data *execute_data, zval *return_value))dlsym(lib, func)) {
                zval return_value;
                ZVAL_UNDEF(&return_value);
                func_ptr(execute_data, &return_value);
                if (execute_data->return_value) {
                    ZVAL_COPY(execute_data->return_value, &return_value);
                } else {
                    zval_ptr_dtor(&return_value);
                }
            } else {
                std::cout << "Could not find C function " << func << " in file " << file << std::endl;
                exit(1);
            }
            return;
        }
    }
    original_zend_execute_ex(execute_data);
}

zend_result minit(int, int) {
    original_zend_execute_ex = zend_execute_ex;
    zend_execute_ex = my_zend_execute_ex;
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
    .version = "0.0.0",
    .build_id = ZEND_MODULE_BUILD_ID,
};
    ZEND_DLEXPORT zend_module_entry *get_module(void) {
        return &module_entry;
    }
}
