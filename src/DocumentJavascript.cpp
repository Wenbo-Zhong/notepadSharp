#include "DocumentJavascript.h"
#include "DocumentScripts.h"
#include "quickjs.h"
#include <chrono>
#include <memory>
#include <stdexcept>

namespace {
// Neither quickjs-libc nor any host I/O bindings are linked or registered.
class Runtime {
    JSRuntime *runtime_ = nullptr;
    JSContext *context_ = nullptr;
    std::chrono::steady_clock::time_point deadline_;
    bool formatter_ = false, maths_ = false;
    static int interrupted(JSRuntime *, void *opaque) {
        return std::chrono::steady_clock::now() > static_cast<Runtime *>(opaque)->deadline_;
    }
    std::string exception() {
        JSValue value = JS_GetException(context_);
        const char *text = JS_ToCString(context_,value);
        std::string message = text ? text : "JavaScript 内存或时间限制。";
        JS_FreeCString(context_,text); JS_FreeValue(context_,value);
        return message;
    }
    void load(const char *source, size_t size, const char *name) {
        JSValue value = JS_Eval(context_,source,size,name,JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(value)) throw std::runtime_error(exception());
        JS_FreeValue(context_,value);
    }
    template<size_t N> void load(const char *const (&chunks)[N],const char *name) {
        std::string source;
        for (const auto *chunk : chunks) source += chunk;
        load(source.data(),source.size(),name);
    }
public:
    const ResourceLimits limits;
    explicit Runtime(const ResourceLimits &options) : limits(options) {
        runtime_ = JS_NewRuntime();
        if (!runtime_) throw std::runtime_error("无法创建文本工具运行时。");
        JS_SetMemoryLimit(runtime_,ResourceLimits::mib(limits.scriptMemoryMiB));
        JS_SetMaxStackSize(runtime_,ResourceLimits::kib(limits.scriptStackKiB));
        JS_SetInterruptHandler(runtime_,interrupted,this);
        context_ = JS_NewContext(runtime_);
        if (!context_) { JS_FreeRuntime(runtime_); runtime_ = nullptr; throw std::runtime_error("无法创建文本工具上下文。"); }
    }
    ~Runtime() { JS_FreeContext(context_); JS_FreeRuntime(runtime_); }
    std::string run(bool math, const std::string &input, int argument) {
        deadline_ = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits.scriptTimeMs);
        if (math && !maths_) {
            load(nsMathScript,"mathjax.js"); maths_ = true;
        }
        if (!math && !formatter_) {
            load(nsPrettierScript,"prettier.js");
            load(nsBabelScript,"babel.js");
            load(nsFormatScript,"format.js"); formatter_ = true;
        }
        JSValue global = JS_GetGlobalObject(context_);
        JSValue function = JS_GetPropertyStr(context_,global,math ? "nsMath" : "nsFormat");
        JSValue arguments[] = {JS_NewStringLen(context_,input.data(),input.size()),
                               math ? JS_NewBool(context_,argument) : JS_NewInt32(context_,argument)};
        JSValue result = JS_Call(context_,function,global,2,arguments);
        for (auto value : arguments) JS_FreeValue(context_,value);
        JS_FreeValue(context_,function); JS_FreeValue(context_,global);
        if (JS_IsException(result)) throw std::runtime_error(exception());
        size_t length = 0;
        const char *text = JS_ToCStringLen(context_,&length,result);
        if (!text) { JS_FreeValue(context_,result); throw std::runtime_error(exception()); }
        if (length > ResourceLimits::mib(math ? limits.markdownOutputMiB : limits.toolOutputMiB)) {
            JS_FreeCString(context_,text); JS_FreeValue(context_,result);
            throw std::runtime_error("文本工具结果超过资源限额。");
        }
        std::string output(text,length);
        JS_FreeCString(context_,text); JS_FreeValue(context_,result);
        JS_RunGC(runtime_);
        return output;
    }
};
bool run(bool maths, const std::string &input, int argument, std::string &output, std::string &error,const ResourceLimits &limits) {
    // Each thread owns its context; reset after failures, including interrupted parses.
    thread_local std::unique_ptr<Runtime> runtime;
    try {
        if (!validateResourceLimits(limits)) throw std::runtime_error("文本工具资源限额无效。");
        if (!runtime || runtime->limits != limits) runtime = std::make_unique<Runtime>(limits);
        auto result = runtime->run(maths,input,argument);
        output = std::move(result); error.clear(); return true;
    } catch (const std::exception &failure) {
        runtime.reset(); error = failure.what(); return false;
    }
}
}
bool DocumentJavascript::format(const std::string &input,int indent,std::string &output,std::string &error,const ResourceLimits &limits) {
    if (input.size() > ResourceLimits::mib(limits.toolInputMiB)) { error = "格式化输入超过资源限额。"; return false; }
    return run(false,input,indent,output,error,limits);
}
bool DocumentJavascript::math(const std::string &input,bool display,std::string &svg,std::string &error,const ResourceLimits &limits) {
    if (input.size() > 16384) { error = "公式超过 16 KiB。"; return false; }
    return run(true,input,display,svg,error,limits);
}
