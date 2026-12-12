#include <node_api.h>
#include "framework/dsp/formula_curve.hpp"
#include <cstring>

namespace {
napi_value compile(napi_env env, napi_callback_info info) {
    napi_value argv[1], result;
    size_t argc=1, size=0, written=0;
    napi_valuetype type;
    if(napi_get_cb_info(env,info,&argc,argv,nullptr,nullptr)!=napi_ok)return nullptr;
    if(argc!=1 || napi_typeof(env,argv[0],&type)!=napi_ok || type!=napi_string){
        napi_throw_type_error(env,nullptr,"Expected a formula string");return nullptr;
    }
    if(napi_get_value_string_utf8(env,argv[0],nullptr,0,&size)!=napi_ok)return nullptr;
    if(size>256){napi_get_null(env,&result);return result;}
    char text[257]{};
    if(napi_get_value_string_utf8(env,argv[0],text,sizeof(text),&written)!=napi_ok)return nullptr;
    auto curve=hyperdsp::compile_formula_curve(std::string_view(text,written));
    if(!curve.valid){napi_get_null(env,&result);return result;}
    napi_value buffer;
    void* data=nullptr;
    if(napi_create_arraybuffer(env,sizeof(float)*curve.size,&data,&buffer)!=napi_ok)return nullptr;
    std::memcpy(data,curve.points.data(),sizeof(float)*curve.size);
    if(napi_create_typedarray(env,napi_float32_array,curve.size,buffer,0,&result)!=napi_ok)return nullptr;
    return result;
}
}
NAPI_MODULE_INIT() {
    napi_value fn;
    if(napi_create_function(env,"compileFormula",NAPI_AUTO_LENGTH,compile,nullptr,&fn)!=napi_ok ||
       napi_set_named_property(env,exports,"compileFormula",fn)!=napi_ok)return nullptr;
    return exports;
}
