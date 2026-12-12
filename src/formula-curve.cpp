#include "framework/dsp/formula_curve.hpp"
#include "tinyexpr.h"
#include <memory>
#include <string>

namespace hyperdsp {
namespace {
bool allowed(std::string_view text){
    if(text.empty()||text.size()>256)return false;
    // Explicit scalar grammar; exclude combinatorial functions, sequences,
    // user callbacks, and non-ASCII. Bounded text also bounds AST depth.
    for(size_t i=0;i<text.size();){
        const char c=text[i];
        if(c>='a'&&c<='z'){
            const size_t start=i++;
            while(i<text.size()&&text[i]>='a'&&text[i]<='z')++i;
            const auto name=text.substr(start,i-start);
            constexpr std::string_view names[]={"p","pi","e","sin","cos","abs","sqrt","floor","ceil","exp","ln","log","tan","atan","tanh"};
            if(std::find(std::begin(names),std::end(names),name)==std::end(names))return false;
        }else{
            if(!((c>='0'&&c<='9')||std::string_view(" .+-*/%^()\t").find(c)!=std::string_view::npos))return false;
            ++i;
        }
    }
    return true;
}
}
FormulaCurve compile_formula_curve(std::string_view text){
    if(!allowed(text))return {};
    std::string expression(text);
    double phase=0;
    const te_variable variable{"p",&phase,TE_VARIABLE,nullptr};
    int error=0;
    std::unique_ptr<te_expr,decltype(&te_free)> ast(te_compile(expression.c_str(),&variable,1,&error),te_free);
    if(!ast)return {};
    FormulaCurve result;
    for(unsigned i=0;i<FormulaCurve::size;++i){
        phase=double(i)/FormulaCurve::size;
        const double v=te_eval(ast.get());
        if(!std::isfinite(v))return {};
        result.points[i]=float(std::clamp(v,-1.,1.));
    }
    // Also check the right endpoint for singularities.
    phase=1.;
    if(!std::isfinite(te_eval(ast.get())))return {};
    result.valid=true;return result;
}
}
