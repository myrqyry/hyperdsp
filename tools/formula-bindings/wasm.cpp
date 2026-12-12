#include "framework/dsp/formula_curve.hpp"
#include <cstdint>
namespace {
char input[256]{};
hyperdsp::FormulaCurve output;
}
extern "C" {
uintptr_t formula_input(){return reinterpret_cast<uintptr_t>(input);}
uintptr_t formula_output(){return reinterpret_cast<uintptr_t>(output.points.data());}
int formula_compile(unsigned length){
    if(length>sizeof(input)){output={};return 0;}
    output=hyperdsp::compile_formula_curve(std::string_view(input,length));
    return output.valid?1:0;
}
}

// This reactor uses -fno-exceptions; fail closed on OOM instead of
// depending on the distro's unavailable C++ exception runtime.
#include <cstdlib>
void* operator new(size_t size){
    if(auto* p=std::malloc(size?size:1))return p;
    __builtin_trap();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,size_t) noexcept {std::free(p);}
